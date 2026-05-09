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

global isr_timer_stub
global isr_keyboard_stub
global isr_syscall_stub

; ── Timer (IRQ0 → INT 0x20) ──────────────────────────────────────────
; Chamado ~18 vezes por segundo (frequência padrão do PIT — Programmable
; Interval Timer). Mais tarde podemos reprogramar para 100Hz ou 1000Hz.
isr_timer_stub:
    pusha                        ; salva EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI
    call isr_timer_handler       ; chama handler em C (sem argumentos)
    popa                         ; restaura registradores
    iret                         ; retorna: desempilha EIP + CS + EFLAGS

; ── Teclado (IRQ1 → INT 0x21) ────────────────────────────────────────
isr_keyboard_stub:
    pusha
    call isr_keyboard_handler
    popa
    iret

; ── Syscall (INT 0x80) ───────────────────────────────────────────────
; Chamado de ring3 via "int 0x80".
; Convenção: EAX = número do syscall, EBX = primeiro argumento.
;
; A CPU já trocou para a stack do kernel (via TSS.esp0) e empilhou:
;   SS3, ESP3, EFLAGS, CS3, EIP3  (frame de retorno para ring3)
;
; Depois de PUSHA, layout da stack (ESP=0 no topo):
;   ESP+0:  EDI          ← PUSHA push order: EAX,ECX,EDX,EBX,ESP,EBP,ESI,EDI
;   ESP+4:  ESI
;   ESP+8:  EBP
;   ESP+12: ESP (orig)
;   ESP+16: EBX          ← arg1
;   ESP+20: EDX
;   ESP+24: ECX
;   ESP+28: EAX          ← syscall number
;   ESP+32: EIP3 (frame de IRET começa aqui)
;   ...
;
; Para chamar syscall_dispatch(num, arg1) em cdecl (args pushed right-to-left):
;   push arg1  → push [ESP+16]  (EBX)
;   push num   → push [ESP+32]  (EAX — ESP mudou +4 após push anterior)
;
isr_syscall_stub:
    pusha
    push dword [esp + 16]    ; EBX = arg1   (segundo parâmetro)
    push dword [esp + 32]    ; EAX = num    (primeiro parâmetro, offset +4 por causa do push anterior)
    call syscall_dispatch
    add esp, 8               ; limpa os 2 argumentos da stack
    popa
    iret                     ; retorna para ring3 — CPU restaura SS3:ESP3
