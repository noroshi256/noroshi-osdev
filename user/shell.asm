; shell.asm — Shell interativo ring3 do NoroshiOS
;
; Roda com CPL=3. Toda comunicação com o kernel é via int 0x80.
;
; Convenção de syscall:
;   eax = número     ebx = arg1     ecx = arg2
;   sys_write (1): ebx = ptr string null-terminated
;   sys_exit  (2): (sem args)
;   sys_read  (3): ebx = ptr buffer, ecx = tamanho máximo → eax = chars lidos

[bits 32]

global shell_main
global idle_task

; ── Dados somente-leitura ─────────────────────────────────────────────
section .rodata

msg_banner   db "================================", 10, 0
msg_title    db "  NoroshiOS Shell  [ring3 CPL=3]", 10, 0
msg_banner2  db "================================", 10, 0
msg_hint     db "  Digite 'help' para ver os comandos", 10, 0
msg_prompt   db 10, "[noroshi]$ ", 0
msg_newline  db 10, 0
msg_unknown  db "  comando desconhecido: ", 0
msg_help     db "  Comandos disponíveis:", 10,
             db "    help     - esta mensagem", 10,
             db "    version  - versao do sistema", 10,
             db "    yield    - cede a CPU para a proxima task", 10, 0
msg_yielded  db "  [yield] CPU cedida e recuperada.", 10, 0
msg_version  db "  NoroshiOS v0.5 — ring3 + syscalls + shell interativo", 10, 0

; Strings de comparação (terminadas em null)
cmd_help     db "help", 0
cmd_version  db "version", 0
cmd_yield    db "yield", 0

msg_idle     db "[idle] tick", 10, 0

; ── Buffer de entrada (variável não-inicializada em .bss) ─────────────
; .bss ocupa zero bytes no binário, mas o linker reserva espaço em RAM.
; O kernel escreve aqui durante sys_read — funciona porque temos
; identity mapping (virtual == físico) em toda a área do kernel/shell.
section .bss

input_buf resb 128    ; buffer para a linha digitada pelo usuário

; ── Código ───────────────────────────────────────────────────────────
section .text

; str_eq — compara strings em [esi] e [edi] byte a byte
; Retorna: ZF=1 se iguais, ZF=0 se diferentes
; Não preserva ESI/EDI (o chamador recarrega antes de usar)
str_eq:
.next:
    mov al, [esi]
    cmp al, [edi]
    jne .done        ; chars diferentes → ZF=0 (não igual)
    test al, al
    jz  .done        ; ambos chegaram ao '\0' → ZF=1 (igual)
    inc esi
    inc edi
    jmp .next
.done:
    ret

; ─────────────────────────────────────────────────────────────────────
shell_main:

    ; Banner de boas-vindas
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
    mov ebx, msg_hint
    int 0x80

; ── Loop principal do shell ───────────────────────────────────────────
.prompt:
    ; Imprime prompt
    mov eax, 1
    mov ebx, msg_prompt
    int 0x80

    ; Lê uma linha do teclado (bloqueante — sys_read aguarda Enter)
    ; eax recebe o número de caracteres lidos (sem contar o '\0')
    mov eax, 3
    mov ebx, input_buf
    mov ecx, 128
    int 0x80

    ; Linha vazia? (Enter pressionado sem digitar nada)
    cmp byte [input_buf], 0
    je  .prompt

    ; ── Despacho de comandos ─────────────────────────────────────────

    mov esi, input_buf
    mov edi, cmd_help
    call str_eq
    jne .check_version

    mov eax, 1
    mov ebx, msg_help
    int 0x80
    jmp .prompt

.check_version:
    mov esi, input_buf
    mov edi, cmd_version
    call str_eq
    jne .check_yield

    mov eax, 1
    mov ebx, msg_version
    int 0x80
    jmp .prompt

.check_yield:
    mov esi, input_buf
    mov edi, cmd_yield
    call str_eq
    jne .unknown

    ; sys_yield: cede a CPU agora — o kernel vai para a próxima task
    ; e só volta aqui no próximo quantum desta task.
    mov eax, 4
    int 0x80

    ; Quando chegarmos aqui, esta task recuperou a CPU novamente.
    mov eax, 1
    mov ebx, msg_yielded
    int 0x80
    jmp .prompt

.unknown:
    ; Comando não reconhecido — repete o que o usuário digitou
    mov eax, 1
    mov ebx, msg_unknown
    int 0x80

    mov eax, 1
    mov ebx, input_buf
    int 0x80

    mov eax, 1
    mov ebx, msg_newline
    int 0x80

    jmp .prompt

; ─────────────────────────────────────────────────────────────────────
; idle_task — task de segundo plano (etapa 10: context switch)
;
; Roda em ring3, nunca termina. Serve para demonstrar que o scheduler
; comuta entre tasks: a cada N ticks o timer interrompe o shell e
; executa idle_task por um quantum, e vice-versa.
;
; Por que não usa HLT?
;   HLT é instrução privilegiada (ring0). Ring3 causaria #GP.
;   sys_sleep dorme 18 ticks (~1s) e cede a CPU sem spin — muito mais eficiente.
idle_task:
    mov eax, 1
    mov ebx, msg_idle
    int 0x80
.loop:
    mov eax, 5     ; sys_sleep(18): dorme ~1 segundo (18 ticks do PIT)
    mov ebx, 18
    int 0x80
    jmp .loop
