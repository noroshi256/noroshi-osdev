/* kernel.c — Kernel NoroshiOS
 *
 * Sem libc aqui. Tudo que usamos, escrevemos do zero.
 *
 * Etapa 3: VGA (framebuffer de texto 80x25)
 * Etapa 4: IDT + interrupções (timer + teclado)
 * Etapa 5: PMM — gerenciamento de memória física (bitmap allocator)
 */

/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 1 — VGA
 *
 * O framebuffer VGA de texto fica em 0xB8000. São 80×25 células,
 * cada uma com 2 bytes: [caractere ASCII][atributo de cor].
 * ═══════════════════════════════════════════════════════════════════ */

#define VGA_ADDRESS 0xB8000
#define VGA_COLS    80
#define VGA_ROWS    25

#define COLOR_BLACK   0
#define COLOR_BLUE    1
#define COLOR_GREEN   2
#define COLOR_CYAN    3
#define COLOR_RED     4
#define COLOR_MAGENTA 5
#define COLOR_BROWN   6
#define COLOR_GRAY    7
#define COLOR_WHITE   15

#define make_color(fg, bg) ((bg << 4) | fg)

static volatile unsigned short* vga = (unsigned short*)VGA_ADDRESS;

static int cursor_col = 0;
static int cursor_row = 0;

void vga_clear(void) {
    unsigned char color = make_color(COLOR_GRAY, COLOR_BLACK);
    unsigned short blank = (' ') | (color << 8);
    for (int i = 0; i < VGA_ROWS * VGA_COLS; i++)
        vga[i] = blank;
    cursor_col = 0;
    cursor_row = 0;
}

void vga_scroll(void) {
    for (int row = 1; row < VGA_ROWS; row++)
        for (int col = 0; col < VGA_COLS; col++)
            vga[(row - 1) * VGA_COLS + col] = vga[row * VGA_COLS + col];

    unsigned char color = make_color(COLOR_GRAY, COLOR_BLACK);
    unsigned short blank = (' ') | (color << 8);
    for (int col = 0; col < VGA_COLS; col++)
        vga[(VGA_ROWS - 1) * VGA_COLS + col] = blank;

    cursor_row = VGA_ROWS - 1;
}

void vga_putchar(char c, unsigned char color) {
    if (c == '\n') {
        cursor_col = 0;
        cursor_row++;
        if (cursor_row >= VGA_ROWS) vga_scroll();
        return;
    }
    vga[cursor_row * VGA_COLS + cursor_col] = (unsigned short)c | ((unsigned short)color << 8);
    cursor_col++;
    if (cursor_col >= VGA_COLS) {
        cursor_col = 0;
        cursor_row++;
    }
    if (cursor_row >= VGA_ROWS) vga_scroll();
}

void vga_print(const char* str, unsigned char color) {
    for (int i = 0; str[i] != '\0'; i++)
        vga_putchar(str[i], color);
}

void vga_print_ln(const char* str, unsigned char color) {
    vga_print(str, color);
    vga_putchar('\n', color);
}

/* vga_print_dec — imprime um inteiro sem sinal em decimal
 *
 * Sem printf, sem itoa da libc. A lógica é:
 *   1. Extrai dígitos do menos significativo ao mais (% 10, / 10)
 *   2. Guarda em buffer reverso
 *   3. Imprime ao contrário
 */
void vga_print_dec(unsigned int n, unsigned char color) {
    if (n == 0) { vga_putchar('0', color); return; }

    char buf[10];   /* 2^32 = 4294967296 → máximo 10 dígitos */
    int i = 0;
    while (n > 0) {
        buf[i++] = '0' + (n % 10);   /* dígito menos significativo */
        n /= 10;
    }
    for (int j = i - 1; j >= 0; j--)   /* imprime na ordem certa */
        vga_putchar(buf[j], color);
}

/* vga_print_hex — imprime um endereço como 0x00000000
 *
 * Útil para mostrar endereços físicos de páginas alocadas.
 * Sempre imprime 8 dígitos hex (32 bits completos).
 */
void vga_print_hex(unsigned int n, unsigned char color) {
    const char hex[] = "0123456789ABCDEF";
    vga_print("0x", color);
    for (int i = 7; i >= 0; i--)                    /* do nibble mais alto ao mais baixo */
        vga_putchar(hex[(n >> (i * 4)) & 0xF], color);
}


/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 2 — PORT I/O
 * ═══════════════════════════════════════════════════════════════════ */

static inline void outb(unsigned short port, unsigned char val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline unsigned char inb(unsigned short port) {
    unsigned char ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void pic_eoi(void) {
    outb(0x20, 0x20);
}


/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 3 — HANDLERS DE INTERRUPÇÃO (Etapa 4)
 * ═══════════════════════════════════════════════════════════════════ */

static const char scancode_map[58] = {
    0,   27,  '1', '2', '3', '4', '5', '6',
    '7', '8', '9', '0', '-', '=',   8,  '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',
    'o', 'p', '[', ']', '\n',  0,  'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';',
    '\'','`',   0, '\\','z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/',   0,  '*',
    0,   ' '
};

static volatile unsigned int timer_ticks = 0;

void isr_timer_handler(void) {
    timer_ticks++;
    pic_eoi();
}

void isr_keyboard_handler(void) {
    unsigned char scancode = inb(0x60);

    if (scancode & 0x80) { pic_eoi(); return; }   /* key release — ignora */

    if (scancode < sizeof(scancode_map)) {
        char c = scancode_map[scancode];
        if (c == 8) {
            if (cursor_col > 0) {
                cursor_col--;
            } else if (cursor_row > 0) {
                cursor_row--;
                cursor_col = VGA_COLS - 1;
            }
            unsigned char color = make_color(COLOR_GRAY, COLOR_BLACK);
            vga[cursor_row * VGA_COLS + cursor_col] = ' ' | ((unsigned short)color << 8);
        } else if (c != 0) {
            vga_putchar(c, make_color(COLOR_WHITE, COLOR_BLACK));
        }
    }

    pic_eoi();
}


/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 4 — KERNEL MAIN
 * ═══════════════════════════════════════════════════════════════════ */

extern void  idt_init(void);
extern void  pmm_init(void);
extern void* pmm_alloc_page(void);
extern void  pmm_free_page(void* addr);
extern int   pmm_free_count(void);
extern void  paging_init(void);
extern unsigned int paging_pd_addr(void);
extern unsigned int paging_get_cr3(void);

void kernel_main(void) {
    vga_clear();

    vga_print_ln("==============================", make_color(COLOR_CYAN,  COLOR_BLACK));
    vga_print_ln("   NoroshiOS v0.4 - Kernel    ", make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print_ln("==============================", make_color(COLOR_CYAN,  COLOR_BLACK));
    vga_putchar('\n', 0);

    /* ── IDT ── */
    idt_init();
    vga_print_ln("[IDT] OK  (timer + teclado ativos)", make_color(COLOR_GREEN, COLOR_BLACK));

    /* ── PMM ── */
    pmm_init();
    vga_print    ("[PMM] OK  ", make_color(COLOR_GREEN, COLOR_BLACK));
    vga_print_dec(pmm_free_count(), make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print_ln (" paginas livres (15 MB)", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_putchar('\n', 0);

    /* ── PAGINAÇÃO ── */
    vga_print_ln("[PGN] Inicializando...", make_color(COLOR_CYAN, COLOR_BLACK));

    /* paging_init aloca 5 páginas do PMM:
     *   1 Page Directory + 4 Page Tables
     * e em seguida liga a MMU via CR0. */
    paging_init();

    vga_print    ("[PGN] Page Directory: ", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_print_hex(paging_pd_addr(),        make_color(COLOR_WHITE, COLOR_BLACK));
    vga_putchar('\n', 0);

    vga_print    ("[PGN] CR3 carregado:  ", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_print_hex(paging_get_cr3(),        make_color(COLOR_WHITE, COLOR_BLACK));
    vga_putchar('\n', 0);

    vga_print    ("[PGN] Mapeamento:     ", make_color(COLOR_GRAY,  COLOR_BLACK));
    vga_print_ln ("0x000000 - 0xFFFFFF (16MB, virtual == fisico)", make_color(COLOR_WHITE, COLOR_BLACK));

    vga_print    ("[PGN] MMU ativa!  ", make_color(COLOR_GREEN, COLOR_BLACK));
    vga_print_dec(pmm_free_count(), make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print_ln (" paginas livres (5 usadas pelas tabelas)", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_putchar('\n', 0);

    /* ── Teste de paginação ──
     *
     * Aloca uma página via PMM (via endereço virtual, pós-paginação).
     * Com identity mapping, virtual 0x105000 == físico 0x105000.
     * Escrevemos um valor mágico e relemos — se bater, a MMU está
     * traduzindo corretamente e a memória está acessível.
     */
    vga_print_ln("[TESTE PGN] Alocando pagina via MMU:", make_color(COLOR_CYAN, COLOR_BLACK));

    unsigned int* pg = (unsigned int*)pmm_alloc_page();
    vga_print    ("  addr:    ", make_color(COLOR_GRAY,  COLOR_BLACK));
    vga_print_hex((unsigned int)pg, make_color(COLOR_WHITE, COLOR_BLACK));
    vga_putchar('\n', 0);

    pg[0] = 0xCAFEBABE;   /* escreve valor mágico na página */

    vga_print    ("  escrito: 0xCAFEBABE  lido: ", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_print_hex(pg[0], make_color(COLOR_WHITE, COLOR_BLACK));

    if (pg[0] == 0xCAFEBABE)
        vga_print_ln("  OK!", make_color(COLOR_GREEN, COLOR_BLACK));
    else
        vga_print_ln("  ERRO!", make_color(COLOR_RED, COLOR_BLACK));

    pmm_free_page(pg);
    vga_putchar('\n', 0);

    vga_print_ln("Teclado pronto. Digite:", make_color(COLOR_GRAY, COLOR_BLACK));
    vga_print   ("> ", make_color(COLOR_CYAN, COLOR_BLACK));

    for (;;) {
        __asm__ volatile ("hlt");
    }
}
