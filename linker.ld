/* linker.ld — Script do linker
 *
 * Controla exatamente como os arquivos objeto são montados no binário final.
 * Sem isso, o linker decide a ordem sozinho e kernel_main pode não ser o primeiro.
 */

ENTRY(kernel_main)      /* símbolo de entrada (informativo) */

SECTIONS {
    . = 0x1000;         /* endereço base — onde o bootloader vai carregar o kernel */

    .text : {
        *(.text.entry)  /* entry.asm vem PRIMEIRO — garante que é o byte 0x1000 */
        *(.text*)       /* resto do código depois */
    }

    .rodata : {
        *(.rodata*)     /* strings constantes (nossos msg_*) */
    }

    .data : {
        *(.data*)       /* variáveis globais inicializadas */
    }

    .bss : {
        *(.bss*)        /* variáveis globais não-inicializadas (cursor_col, cursor_row) */
    }
}
