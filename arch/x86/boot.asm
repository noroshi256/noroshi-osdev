; boot.asm — Bootloader: lê kernel do disco, entra em modo protegido, executa kernel
;
; Fluxo:
;   1. BIOS nos coloca em 0x7C00 (modo real, 16-bit)
;   2. Lemos os setores seguintes do disco (onde o kernel está) para 0x1000
;   3. Configuramos a GDT
;   4. Ativamos modo protegido
;   5. Saltamos para 0x1000 — o kernel assume o controle

[bits 16]
[org 0x7C00]

KERNEL_OFFSET equ 0x1000   ; endereço onde vamos carregar o kernel na RAM

start:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00

    mov si, msg_boot
    call print_real

    ; ── Carrega o kernel do disco ─────────────────────────────
    call load_kernel

    mov si, msg_pm
    call print_real

    ; ── Entra em modo protegido ───────────────────────────────
    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or  eax, 0x1
    mov cr0, eax
    jmp CODE_SEG:protected_mode


; load_kernel — lê setores do disco usando BIOS int 0x13
;
; int 0x13, função 0x02 (read sectors):
;   ah = 0x02       função "ler setores"
;   al = quantidade de setores a ler
;   ch = cilindro (0 = primeiro)
;   cl = setor    (1-based! setor 1 = boot, setor 2 = primeiro após boot)
;   dh = cabeça   (0 = primeira)
;   dl = drive    (0x00 = floppy, 0x80 = HD — BIOS passa o drive em DL)
;   es:bx = endereço de memória onde gravar os dados lidos
load_kernel:
    mov bx, KERNEL_OFFSET   ; es:bx = 0x0000:0x1000 (onde gravar na RAM)
    mov ah, 0x02             ; função: ler setores
    mov al, 64               ; quantidade de setores (64 * 512 = 32 KB)
                             ; folga pro modo KTEST (kernel-test.bin > 15KB)
    mov ch, 0                ; cilindro 0
    mov cl, 2                ; começa no setor 2 (setor 1 é o bootloader)
    mov dh, 0                ; cabeça 0
                             ; dl já tem o número do drive (passado pelo BIOS)
    int 0x13

    ; Verifica se a leitura funcionou
    ; int 0x13 seta a carry flag se houve erro
    jc disk_error
    ret

disk_error:
    mov si, msg_disk_err
    call print_real
    hlt


print_real:
    mov ah, 0x0E
.loop:
    lodsb
    test al, al
    jz .done
    int 0x10
    jmp .loop
.done:
    ret


msg_boot     db "Bootloader iniciado. Carregando kernel...", 0x0D, 0x0A, 0
msg_pm       db "Entrando em modo protegido...", 0x0D, 0x0A, 0
msg_disk_err db "ERRO: falha ao ler disco!", 0x0D, 0x0A, 0


; ─────────────────────────────────────────────────────────────
;  GDT
; ─────────────────────────────────────────────────────────────
gdt_start:
gdt_null:
    dd 0x00000000
    dd 0x00000000

gdt_code:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10011010b
    db 11001111b
    db 0x00

gdt_data:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10010010b
    db 11001111b
    db 0x00

gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

CODE_SEG equ gdt_code - gdt_start
DATA_SEG equ gdt_data - gdt_start


; ─────────────────────────────────────────────────────────────
;  MODO PROTEGIDO (32-bit)
; ─────────────────────────────────────────────────────────────
[bits 32]

protected_mode:
    mov ax, DATA_SEG
    mov ds, ax
    mov ss, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    mov ebp, 0x90000
    mov esp, ebp

    ; Salta para o kernel que carregamos em 0x1000
    call KERNEL_OFFSET

    ; Se o kernel retornar (nunca deve), trava aqui
hang:
    hlt
    jmp hang


; ─────────────────────────────────────────────────────────────
;  Assinatura de boot
; ─────────────────────────────────────────────────────────────
times 510 - ($ - $$) db 0
dw 0xAA55
