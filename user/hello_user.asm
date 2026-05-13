; hello_user.asm — programa ring3 (etapas 16+17: heap + fork)
;
; Syscalls:
;   1  = sys_write(ptr)        — imprime no VGA
;   2  = sys_exit()            — encerra a task
;   5  = sys_sleep(ticks)
;   12 = sys_brk(new_end)      — expande heap; 0 = consulta break atual
;   13 = sys_fork()            — clona processo; pai recebe PID, filho recebe 0

[bits 32]

section .text
global _start

_start:
    mov eax, 1
    mov ebx, msg_start
    int 0x80

    ; ── Etapa 16: valida sys_brk ───────────────────────────────────────
    mov eax, 12
    mov ebx, 0
    int 0x80              ; eax = heap_end atual

    mov ecx, eax
    add ecx, 4096
    mov eax, 12
    mov ebx, ecx
    int 0x80              ; aloca 1 página
    cmp eax, -1
    je  .brk_fail

    mov edi, 0x10000000   ; escreve e lê do início do heap
    mov byte [edi], 0x42
    cmp byte [edi], 0x42
    jne .brk_fail

    mov eax, 1
    mov ebx, msg_brk_ok
    int 0x80

    ; ── Etapa 17: sys_fork ─────────────────────────────────────────────
    mov eax, 13
    int 0x80              ; pai: eax = id do filho; filho: eax = 0

    cmp eax, 0
    je  .child

.parent:
    mov eax, 1
    mov ebx, msg_parent
    int 0x80
.parent_loop:
    mov eax, 5
    mov ebx, 36
    int 0x80
    jmp .parent_loop

.child:
    mov eax, 1
    mov ebx, msg_child
    int 0x80
    ; dorme ~3s antes de sair — tempo pra você ler a mensagem no VGA
    mov eax, 5
    mov ebx, 54
    int 0x80
    mov eax, 1
    mov ebx, msg_child_exit
    int 0x80
    mov eax, 2            ; sys_exit
    int 0x80

.brk_fail:
    mov eax, 1
    mov ebx, msg_brk_fail
    int 0x80
    jmp .parent_loop

section .rodata
msg_start    db "[ELF] Iniciando (etapas 16+17)...", 10, 0
msg_brk_ok   db "[ELF] brk OK - heap validado", 10, 0
msg_brk_fail db "[ELF] ERRO: brk falhou", 10, 0
msg_parent   db "[ELF] fork: sou o PAI", 10, 0
msg_child    db "[ELF] fork: sou o FILHO (eax=0) - aguardando...", 10, 0
msg_child_exit db "[ELF] fork: FILHO encerrando (sys_exit)", 10, 0
