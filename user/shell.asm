; shell.asm — Primeiro programa ring3 do NoroshiOS
;
; Este código roda com CPL=3 (modo usuário).
; Não pode chamar funções do kernel diretamente —
; toda comunicação é via "int 0x80" (syscall).
;
; Convenção de syscall (igual ao Linux 32-bit):
;   eax = número do syscall
;   ebx = argumento 1
;   int 0x80

[bits 32]

global shell_main   ; exporta para o kernel.c declarar como extern

; ── Dados ────────────────────────────────────────────────────────────
section .rodata

; 10 = '\n' (newline),  0 = terminador de string
msg_banner  db "================================", 10, 0
msg_title   db "  NoroshiOS Shell  [ring3 CPL=3]", 10, 0
msg_banner2 db "================================", 10, 0
msg_prompt  db 10, "[ring3]> ", 0

; ── Código ───────────────────────────────────────────────────────────
section .text

shell_main:
    ; Imprime banner de boas-vindas via sys_write (syscall 1)
    ; O kernel vai ler a string e imprimir no VGA
    mov eax, 1
    mov ebx, msg_banner
    int 0x80

    mov eax, 1
    mov ebx, msg_title
    int 0x80

    mov eax, 1
    mov ebx, msg_banner2
    int 0x80

    mov eax, 1
    mov ebx, msg_prompt
    int 0x80

    ; Loop infinito — ring3 não tem HLT (instrução privilegiada).
    ; IRQs de timer e teclado continuam disparando normalmente:
    ; a CPU entra em ring0, trata o IRQ, e retorna aqui via IRET.
.idle:
    jmp .idle
