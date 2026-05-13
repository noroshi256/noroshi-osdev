; hello_user.asm — programa ring3 (etapa 16: heap via sys_brk)
;
; Syscalls:
;   1  = sys_write(ptr)        — imprime no VGA
;   2  = sys_exit()            — encerra a task
;   5  = sys_sleep(ticks)      — dorme N ticks
;   12 = sys_brk(new_end)      — expande heap; retorna novo heap_end (ou -1)

[bits 32]

section .text
global _start

_start:
    mov eax, 1
    mov ebx, msg_start
    int 0x80

    ; ── Testa sys_brk ──────────────────────────────────────────────────
    ; Passo 1: consulta o break atual (brk(0))
    mov eax, 12
    mov ebx, 0
    int 0x80
    ; EAX = heap_end atual (deve ser HEAP_BASE = 0x10000000)

    ; Passo 2: aloca 4096 bytes (1 página)
    mov ecx, eax            ; ecx = heap_end atual
    add ecx, 4096           ; ecx = heap_end + 4096
    mov eax, 12
    mov ebx, ecx
    int 0x80
    ; EAX = novo heap_end, ou -1 se falhou

    cmp eax, -1
    je  .brk_fail

    ; Passo 3: usa a memória alocada — escreve e lê de volta
    ; O heap começa em 0x10000000; escrevemos o valor 0x42 no primeiro byte
    mov edi, 0x10000000
    mov byte [edi], 0x42
    cmp byte [edi], 0x42
    jne .rw_fail

    mov eax, 1
    mov ebx, msg_ok
    int 0x80
    jmp .loop

.brk_fail:
    mov eax, 1
    mov ebx, msg_brk_fail
    int 0x80
    jmp .loop

.rw_fail:
    mov eax, 1
    mov ebx, msg_rw_fail
    int 0x80

.loop:
    mov eax, 5
    mov ebx, 36
    int 0x80
    jmp .loop

section .rodata
msg_start    db "[ELF] Hello user! (etapa 16 - heap)", 10, 0
msg_ok       db "[ELF] sys_brk OK - heap alocado e lido com sucesso!", 10, 0
msg_brk_fail db "[ELF] ERRO: sys_brk retornou -1", 10, 0
msg_rw_fail  db "[ELF] ERRO: leitura do heap falhou", 10, 0
