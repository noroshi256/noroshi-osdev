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
             db "    help       - esta mensagem", 10,
             db "    version    - versao do sistema", 10,
             db "    yield      - cede a CPU para a proxima task", 10,
             db "    ls         - lista arquivos do ramdisk", 10,
             db "    cat <arq>  - exibe conteudo de um arquivo", 10,
             db "    exec <arq> - carrega ELF do ramdisk e executa", 10,
             db "    vfs-demo   - demonstracao do ramdisk", 10, 0
msg_yielded  db "  [yield] CPU cedida e recuperada.", 10, 0

; VFS
demo_fname   db "hello.txt", 0
demo_content db "Ola, NoroshiOS! Arquivo em ramdisk.", 10, 0
msg_created  db "  [vfs] arquivo criado: hello.txt", 10, 0
msg_reading  db "  [vfs] lendo hello.txt:", 10, "  > ", 0
msg_notfound db "  erro: arquivo nao encontrado", 10, 0
msg_ls_hdr   db "  Arquivos no ramdisk:", 10, 0
msg_version  db "  NoroshiOS v0.5 — ring3 + syscalls + shell interativo", 10, 0

; Strings de comparação (terminadas em null)
cmd_help     db "help", 0
cmd_version  db "version", 0
cmd_yield    db "yield", 0
cmd_ls       db "ls", 0
cmd_cat      db "cat ", 0      ; prefixo com espaço — comparado via str_starts_with
cmd_vfsdemo  db "vfs-demo", 0
cmd_exec     db "exec ", 0    ; prefixo com espaço — o nome do arquivo vem depois

msg_exec_ok  db "  [exec] task iniciada! Digite 'yield' para ceder a CPU.", 10, 0
msg_exec_err db "  erro: falha ao carregar ELF (arquivo existe?)", 10, 0
msg_idle     db "[idle] tick", 10, 0

; ── Buffer de entrada (variável não-inicializada em .bss) ─────────────
; .bss ocupa zero bytes no binário, mas o linker reserva espaço em RAM.
; O kernel escreve aqui durante sys_read — funciona porque temos
; identity mapping (virtual == físico) em toda a área do kernel/shell.
section .bss

input_buf resb 128    ; buffer para a linha digitada pelo usuário
read_buf  resb 512    ; buffer de leitura para sys_fread / cat
demo_fd   resd 1      ; fd temporário para vfs-demo

; ── Código ───────────────────────────────────────────────────────────
section .text

; str_eq — compara strings em [esi] e [edi] byte a byte
; Retorna: ZF=1 se iguais, ZF=0 se diferentes
; Não preserva ESI/EDI (o chamador recarrega antes de usar)
str_eq:
.next:
    mov al, [esi]
    cmp al, [edi]
    jne .done
    test al, al
    jz  .done
    inc esi
    inc edi
    jmp .next
.done:
    ret

; str_starts_with — verifica se [esi] começa com prefixo [edi]
; Retorna: ZF=1 se sim, ZF=0 se não
; Quando [edi] chega ao '\0', consumimos o prefixo inteiro → match.
str_starts_with:
.next:
    mov al, [edi]
    test al, al
    jz  .match         ; fim do prefixo → ZF=1 (match)
    cmp al, [esi]
    jne .no_match
    inc esi
    inc edi
    jmp .next
.match:
    cmp al, al         ; al=0, 0==0 → ZF=1
    ret
.no_match:
    cmp al, 0xFF       ; 0 != 0xFF → ZF=0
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
    jne .check_ls

    ; sys_yield: cede a CPU agora — o kernel vai para a próxima task
    ; e só volta aqui no próximo quantum desta task.
    mov eax, 4
    int 0x80

    ; Quando chegarmos aqui, esta task recuperou a CPU novamente.
    mov eax, 1
    mov ebx, msg_yielded
    int 0x80
    jmp .prompt

.check_ls:
    mov esi, input_buf
    mov edi, cmd_ls
    call str_eq
    jne .check_cat

    ; sys_list (10): kernel imprime todos os arquivos do ramdisk
    mov eax, 1
    mov ebx, msg_ls_hdr
    int 0x80
    mov eax, 10
    int 0x80
    jmp .prompt

.check_cat:
    ; "cat <arquivo>" — usa str_starts_with para detectar o prefixo "cat "
    mov esi, input_buf
    mov edi, cmd_cat
    call str_starts_with
    jne .check_exec

    ; Após "cat " (4 bytes), ESI aponta para o nome do arquivo
    ; sys_open(6): EBX = nome → fd em EAX
    mov eax, 6
    mov ebx, esi          ; ESI ficou no char após "cat " dentro de str_starts_with
    int 0x80

    cmp eax, 0
    jl  .cat_notfound

    ; sys_fread(9): EBX=fd, ECX=buf → conteúdo em read_buf
    mov ebx, eax
    mov eax, 9
    mov ecx, read_buf
    int 0x80

    ; Imprime o conteúdo lido
    mov eax, 1
    mov ebx, read_buf
    int 0x80
    jmp .prompt

.cat_notfound:
    mov eax, 1
    mov ebx, msg_notfound
    int 0x80
    jmp .prompt

.check_exec:
    ; "exec <arquivo>" — carrega ELF do ramdisk e inicia como nova task
    mov esi, input_buf
    mov edi, cmd_exec
    call str_starts_with
    jne .check_vfsdemo

    ; ESI aponta para o nome do arquivo (após "exec ")
    ; sys_exec(11): ebx = nome do arquivo → retorna 0 (ok) ou -1 (erro)
    mov eax, 11
    mov ebx, esi
    int 0x80

    cmp eax, 0
    jl  .exec_err

    mov eax, 1
    mov ebx, msg_exec_ok
    int 0x80
    jmp .prompt

.exec_err:
    mov eax, 1
    mov ebx, msg_exec_err
    int 0x80
    jmp .prompt

.check_vfsdemo:
    mov esi, input_buf
    mov edi, cmd_vfsdemo
    call str_eq
    jne .unknown

    ; Demonstração do VFS:
    ; 1. Cria "hello.txt"
    mov eax, 7
    mov ebx, demo_fname
    int 0x80
    mov [demo_fd], eax

    mov eax, 1
    mov ebx, msg_created
    int 0x80

    ; 2. Escreve conteúdo nele
    mov eax, 8
    mov ebx, [demo_fd]
    mov ecx, demo_content
    int 0x80

    ; 3. Lê de volta e imprime
    mov eax, 1
    mov ebx, msg_reading
    int 0x80

    mov eax, 9
    mov ebx, [demo_fd]
    mov ecx, read_buf
    int 0x80

    mov eax, 1
    mov ebx, read_buf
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
