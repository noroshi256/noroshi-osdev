; hello_user.asm — programa ring3 carregado pelo ELF loader (etapa 15)
;
; Linkado em 0x08048000 — endereço virtual fora do kernel (>16MB),
; mapeado para páginas físicas privadas via paging_map_user_page().
;
; Demonstra que o ELF loader:
;   1. Leu o program header corretamente (p_vaddr, p_offset, p_filesz)
;   2. Alocou páginas físicas e as mapeou no PD da task
;   3. Copiou o código do ramdisk para as páginas
;   4. Passou o e_entry correto ao scheduler
;
; Syscalls usadas (convenção NoroshiOS: eax=num, ebx=arg1):
;   1 = sys_write(ptr_string)   — imprime no VGA
;   2 = sys_exit()              — encerra a task (TASK_DEAD + yield)
;   5 = sys_sleep(ticks)        — dorme N ticks (~18/s)

[bits 32]

section .text
global _start

_start:
    ; Anuncia que o ELF iniciou
    mov eax, 1
    mov ebx, msg_start
    int 0x80

.loop:
    ; Imprime a mensagem periódica
    mov eax, 1
    mov ebx, msg_tick
    int 0x80

    ; Dorme ~2 segundos (36 ticks a ~18 ticks/s) antes do próximo print
    mov eax, 5
    mov ebx, 36
    int 0x80

    jmp .loop

section .rodata
msg_start db "[ELF] Hello user! Programa carregado do ramdisk.", 10, 0
msg_tick  db "[ELF] tick", 10, 0
