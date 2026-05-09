; entry.asm — Ponto de entrada do kernel
;
; O bootloader pula para o byte 0x1000 (primeiro byte deste arquivo).
; Nossa única responsabilidade aqui é chamar kernel_main().
;
; Por que não colocar isso direto no kernel.c?
; Porque o C não garante em qual ordem o compilador/linker
; vai colocar as funções no binário. Com este arquivo assembly
; e o linker script, GARANTIMOS que o primeiro byte do kernel.bin
; é este "call kernel_main".

[bits 32]
[extern kernel_main]   ; avisa o NASM que kernel_main está em outro arquivo (kernel.c)

section .text.entry    ; seção especial — o linker.ld garante que vem primeiro

call kernel_main       ; chama o kernel

; Se kernel_main retornar (nunca deve acontecer), para aqui
hang:
    hlt
    jmp hang
