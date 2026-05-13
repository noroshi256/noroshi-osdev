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
[extern isr_pagefault_handler]
[extern syscall_dispatch]
[extern sched_tick]
[extern yield_pending]

global isr_timer_stub
global isr_keyboard_stub
global isr_syscall_stub
global isr_pagefault_stub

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

; ── Page Fault (INT 0x0E / #PF) ─────────────────────────────────────
;
; Diferença crucial em relação a outros stubs: a CPU empurra um ERROR CODE
; antes do frame normal (EIP, CS, EFLAGS, ESP3, SS3). Stack na entrada:
;
;   [ESP+ 0]  error_code  ← empurrado pela CPU automaticamente
;   [ESP+ 4]  EIP3        ← endereço da instrução que falhou (não a próxima!)
;   [ESP+ 8]  CS3
;   [ESP+12]  EFLAGS3
;   [ESP+16]  ESP3
;   [ESP+20]  SS3
;
; Após PUSHA (ESP = P), error_code fica em [P+32].
;
; DOIS CAMINHOS após o handler retornar:
;
;   Sem yield (demand paging resolveu): popa → add esp,4 (pula error_code) → iret
;
;   Com yield (task morreu): precisamos normalizar o frame removendo o
;   error_code antes de chamar sched_tick, senão o frame salvo teria 4 bytes
;   extras e o próximo popa+iret ficaria desalinhado.
;   Para isso, deslocamos os 5 words do iret frame 4 bytes pra baixo
;   (sobrescrevendo o slot do error_code) e então chamamos sched_tick
;   como faz o timer_stub.
;
isr_pagefault_stub:
    pusha                         ; ESP = P
    mov eax, cr2                  ; CR2 = endereço virtual que causou o fault
    push eax                      ; arg2: fault_addr,  ESP = P-4
    push dword [esp + 36]         ; arg1: error_code = [P-4+36] = [P+32], ESP = P-8
    call isr_pagefault_handler
    add esp, 8                    ; ESP = P

    cmp dword [yield_pending], 0
    jne .do_yield_pf

    ; Caminho 1: handler resolveu (demand paging) — retoma instrução que falhou
    popa
    add esp, 4                    ; descarta error_code
    iret

.do_yield_pf:
    ; Caminho 2: task morreu — normaliza o frame removendo error_code
    ; Desloca iret frame [P+36..P+52] → [P+32..P+48] (4 bytes pra baixo)
    mov dword [yield_pending], 0
    mov eax, [esp + 36]   ; EIP3    → sobrescreve slot de error_code
    mov [esp + 32], eax
    mov eax, [esp + 40]   ; CS3
    mov [esp + 36], eax
    mov eax, [esp + 44]   ; EFLAGS3
    mov [esp + 40], eax
    mov eax, [esp + 48]   ; ESP3
    mov [esp + 44], eax
    mov eax, [esp + 52]   ; SS3
    mov [esp + 48], eax
    ; Frame em P agora = PUSHA(32B) + iret(20B) — idêntico ao do timer_stub
    push esp
    call sched_tick
    add esp, 4
    mov esp, eax
    popa
    iret
