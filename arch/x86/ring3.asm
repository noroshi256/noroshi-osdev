; ring3.asm — Transição ring 0 → ring 3 via IRET
;
; Não existe instrução "entre em ring 3".
; O truque: forjamos um frame de IRET como se uma interrupção
; tivesse vindo do ring 3, e executamos IRET.
; A CPU "acha" que está retornando para ring 3 e faz a transição.
;
; Frame que IRET espera encontrar na stack (de cima para baixo):
;
;   ┌──────────┐ ← ESP antes do IRET
;   │   EIP    │  endereço de entrada do programa ring3
;   │   CS3    │  seletor do segmento de código ring3 (0x1B)
;   │  EFLAGS  │  flags da CPU (com IF=1 para manter interrupts ativos)
;   │   ESP3   │  stack pointer do ring3
;   │   SS3    │  seletor do segmento de dados ring3 (0x23)
;   └──────────┘
;
; Quando IRET detecta que CS3 tem RPL=3 (ring3), ele também restaura
; ESP3:SS3 — trocando completamente para a stack do ring3.

[bits 32]

RING3_CODE equ 0x1B   ; index 3 × 8 = 0x18, com RPL=3: 0x18 | 0x3
RING3_DATA equ 0x23   ; index 4 × 8 = 0x20, com RPL=3: 0x20 | 0x3

global jump_to_ring3

; jump_to_ring3(entry_point, user_stack)
; Parâmetros em cdecl: entry_point em [esp+4], user_stack em [esp+8]
;
; Obs: depois desse IRET, jump_to_ring3 nunca retorna.
; O kernel "entregou" o controle para o ring 3.

jump_to_ring3:
    cli                       ; garante atomicidade do frame — iret reativa IF via EFLAGS
    mov eax, [esp + 4]    ; entry_point — onde o código ring3 vai começar
    mov ecx, [esp + 8]    ; user_stack  — topo da stack ring3

    ; Configura segmentos de DADOS para ring3 antes do IRET.
    ; Se não fizermos isso, DS/ES/FS/GS ainda têm seletores ring0 (0x10).
    ; Quando ring3 tentar ler dados, a CPU verifica se o DPL do segmento
    ; é >= CPL (ring3). 0x10 tem DPL=0 → ring3 não pode usar → #GP.
    mov bx, RING3_DATA
    mov ds, bx
    mov es, bx
    mov fs, bx
    mov gs, bx

    ; Monta o frame do IRET na stack kernel (order: último empilhado = mais alto)
    push RING3_DATA       ; SS3  — segmento de dados ring3
    push ecx              ; ESP3 — stack pointer ring3
    pushf                 ; EFLAGS atual
    pop ebx
    and ebx, 0xFFFFCFFF   ; zera IOPL (bits 12-13) — ring3 não herda acesso a portas I/O
    or ebx, 0x200         ; seta IF (Interrupt Flag = habilita interrupts em ring3)
    push ebx              ; EFLAGS com IF=1, IOPL=0
    push RING3_CODE       ; CS3  — segmento de código ring3
    push eax              ; EIP  — entry point

    ; A CPU lê o frame, detecta CPL change (CS3.RPL=3 ≠ CPL=0),
    ; troca para a stack ring3 (ESP3:SS3), e pula para EIP.
    ; A partir daqui, CPL=3 — somos ring3.
    iret
    ud2                   ; nunca deve executar — causa #UD imediatamente se chegar aqui
