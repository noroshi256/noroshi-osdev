; isr.asm — Stubs de interrupção em assembly
;
; POR QUE ASSEMBLY AQUI?
; ──────────────────────
; Quando a CPU recebe uma interrupção, ela automaticamente faz push de:
;   [ESP+8]  EFLAGS  — flags do processador
;   [ESP+4]  CS      — seletor de segmento de código
;   [ESP+0]  EIP     — endereço de retorno (onde estava quando foi interrompido)
;
; Para retornar, precisamos de IRET — que desempilha os três juntos.
; Um RET comum só desempilharia EIP e deixaria a stack corrompida.
;
; PUSHA salva todos os registradores de uso geral (EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI).
; POPA os restaura na ordem inversa.
;
; Fluxo de cada stub:
;   CPU entra aqui (stack tem: EIP, CS, EFLAGS no topo)
;   PUSHA → chama handler C → POPA → IRET

[bits 32]

; Declaramos que essas funções existem em kernel.c
; O linker vai resolver os endereços na hora de juntar os .o
[extern isr_timer_handler]
[extern isr_keyboard_handler]
[extern syscall_dispatch]
[extern sched_tick]
[extern yield_pending]

global isr_timer_stub
global isr_keyboard_stub
global isr_syscall_stub

; ── Timer (IRQ0 → INT 0x20) ──────────────────────────────────────────
; Chamado ~18 vezes por segundo (PIT padrão). A cada tick fazemos o
; context switch: salva contexto da task atual, carrega da próxima.
;
; Fluxo detalhado:
;   1. PUSHA              — salva todos os registradores na kernel stack atual
;   2. call isr_timer_handler — incrementa timer_ticks + envia EOI ao PIC
;   3. push esp           — passa o ESP atual (= topo do frame PUSHA) para sched_tick
;   4. call sched_tick    — salva ESP da task atual, escolhe próxima, retorna novo ESP
;   5. add esp, 4         — limpa o argumento pushado
;   6. mov esp, eax       — troca para a kernel stack da próxima task
;   7. POPA + IRET        — restaura registradores e salta para ring3 da próxima task
;
; Por que EOI antes do sched_tick?
;   O EOI libera o PIC para novos IRQs. Se fizéssemos depois do switch,
;   o PIC ficaria bloqueado enquanto restauramos o contexto — perdemos ticks.
isr_timer_stub:
    pusha
    call isr_timer_handler       ; envia EOI + incrementa timer_ticks
    push esp                     ; arg para sched_tick: ESP atual (frame PUSHA)
    call sched_tick              ; retorna novo kernel_esp em EAX
    add esp, 4                   ; limpa argumento
    mov esp, eax                 ; comuta para kernel stack da próxima task
    popa
    iret

; ── Teclado (IRQ1 → INT 0x21) ────────────────────────────────────────
isr_keyboard_stub:
    pusha
    call isr_keyboard_handler
    popa
    iret

; ── Syscall (INT 0x80) ───────────────────────────────────────────────
; Chamado de ring3 via "int 0x80".
; Convenção: EAX=num, EBX=arg1, ECX=arg2.
;
; A CPU já trocou para a stack do kernel (via TSS.esp0) e empilhou:
;   SS3, ESP3, EFLAGS, CS3, EIP3  (frame de retorno para ring3)
;
; Depois de PUSHA, layout da stack (ESP = P):
;   P+ 0: EDI
;   P+ 4: ESI
;   P+ 8: EBP
;   P+12: ESP_orig
;   P+16: EBX  ← arg1
;   P+20: EDX
;   P+24: ECX  ← arg2
;   P+28: EAX  ← num
;   P+32: iret frame (EIP3, CS3, EFLAGS3, ESP3, SS3)
;
; Chamamos syscall_dispatch(num, arg1, arg2, frame) em cdecl (right-to-left):
;   1) push esp              → frame = P           ESP = P-4
;   2) push [P-4+28]=[P+24] → arg2  = ECX         ESP = P-8
;   3) push [P-8+24]=[P+16] → arg1  = EBX         ESP = P-12
;   4) push [P-12+40]=[P+28]→ num   = EAX         ESP = P-16
;
; Após o retorno, EAX contém o valor de retorno de syscall_dispatch.
; Salvamos EAX no slot da PUSHA frame para que ring3 veja o valor em EAX
; depois do IRET.
;
isr_syscall_stub:
    pusha
    ; Após PUSHA, ESP = P (topo do frame).
    ; Passamos 4 argumentos para syscall_dispatch em cdecl (rightmost first):
    ;   push esp              → frame = P          ([P-4]  ← 4º arg)
    ;   push [P-4+28]=[P+24] → arg2  = ECX        ([P-8]  ← 3º arg)
    ;   push [P-8+24]=[P+16] → arg1  = EBX        ([P-12] ← 2º arg)
    ;   push [P-12+40]=[P+28]→ num   = EAX        ([P-16] ← 1º arg)
    push esp                     ; frame (4º parâmetro: endereço do frame PUSHA, usado pelo fork)
    push dword [esp + 28]        ; arg2 = ECX  ([P-4+28]  = [P+24] ✓)
    push dword [esp + 24]        ; arg1 = EBX  ([P-8+24]  = [P+16] ✓)
    push dword [esp + 40]        ; num  = EAX  ([P-12+40] = [P+28] ✓)
    call syscall_dispatch
    add esp, 16                  ; limpa os 4 argumentos — ESP volta ao topo do frame PUSHA
    mov [esp + 28], eax          ; salva retorno no slot EAX do frame antes de qualquer switch

    ; ── sys_yield: troca voluntária de CPU ───────────────────────────
    ; Se yield_pending=1, fazemos o mesmo context switch do isr_timer_stub.
    ; Neste ponto ESP aponta para o frame PUSHA idêntico ao que o timer usa
    ; (cross-privilege INT da ring3 produziu o mesmo SS3:ESP3:EFLAGS:CS3:EIP3).
    cmp dword [yield_pending], 0
    je .no_yield
    mov dword [yield_pending], 0   ; consome o flag antes de trocar
    push esp                       ; arg para sched_tick: topo do frame atual
    call sched_tick                ; salva task atual, retorna kernel_esp da próxima
    add esp, 4
    mov esp, eax                   ; comuta para kernel stack da próxima task
.no_yield:
    popa
    iret                     ; retorna para ring3 — CPU restaura SS3:ESP3
