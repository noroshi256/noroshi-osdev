/* pmm.c — Physical Memory Manager (Gerenciador de Memória Física)
 *
 * Estratégia: Bitmap Allocator
 *
 * Dividimos a RAM em páginas de 4KB. Para cada página, guardamos
 * 1 bit no bitmap:
 *   bit = 0 → página LIVRE
 *   bit = 1 → página OCUPADA
 *
 * Para 16MB de RAM:
 *   16MB / 4KB = 4096 páginas
 *   4096 bits  = 512 bytes de bitmap
 *
 * É compacto (512 bytes) e rápido (escanear 512 bytes para achar uma
 * página livre é barato). A alternativa — linked list de blocos livres
 * — é mais complexa e vem mais pra frente (buddy allocator, etc).
 */

#define PAGE_SIZE    4096                               /* 4KB por página */
#define MEM_TOTAL_MB 16                                 /* assumimos 16MB de RAM */
#define MEM_TOTAL    (MEM_TOTAL_MB * 1024 * 1024)       /* 16.777.216 bytes */
#define PAGE_COUNT   (MEM_TOTAL / PAGE_SIZE)            /* 4096 páginas */
#define BITMAP_BYTES (PAGE_COUNT / 8)                   /* 512 bytes */

/* O bitmap — 512 bytes, cada bit representa 4KB de RAM física */
static unsigned char bitmap[BITMAP_BYTES];

/* Quantas páginas livres restam */
static int free_pages = 0;

/* ── Operações de bit ──────────────────────────────────────────────
 *
 * Para acessar o bit N:
 *   byte  = N / 8   → qual byte do bitmap
 *   bit   = N % 8   → qual bit dentro desse byte
 *
 * Exemplo: página 10 → byte 1, bit 2
 *   bitmap[1] & (1 << 2)
 */
static void bitmap_set(int page) {
    bitmap[page / 8] |= (1 << (page % 8));    /* seta bit = OCUPADA */
}

static void bitmap_clear(int page) {
    bitmap[page / 8] &= ~(1 << (page % 8));   /* limpa bit = LIVRE */
}

static int bitmap_test(int page) {
    return bitmap[page / 8] & (1 << (page % 8));   /* 0 = livre, != 0 = ocupada */
}

/* ── Conversão endereço ↔ página ───────────────────────────────────
 *
 * Página 0 → endereço 0x000000
 * Página 1 → endereço 0x001000
 * Página N → endereço N * 4096
 */
#define ADDR_TO_PAGE(addr)  ((unsigned int)(addr) / PAGE_SIZE)
#define PAGE_TO_ADDR(page)  ((void*)((unsigned int)(page) * PAGE_SIZE))

/* ── API pública ───────────────────────────────────────────────── */

/* pmm_init — inicializa o gerenciador de memória
 *
 * Estratégia conservadora:
 *   1. Começa marcando TUDO como OCUPADO
 *   2. Libera apenas o que sabemos que está disponível
 *
 * Isso é mais seguro do que o contrário — se errarmos e liberar
 * algo que está em uso, corrompemos o sistema. Melhor ter menos
 * memória disponível do que corromper o kernel.
 */
void pmm_init(void) {
    /* Passo 1: marca todas as 4096 páginas como OCUPADAS
     * 0xFF = 11111111b = todos os bits em 1 */
    for (int i = 0; i < BITMAP_BYTES; i++)
        bitmap[i] = 0xFF;

    free_pages = 0;

    /* Passo 2: libera a memória acima de 1MB
     *
     * O primeiro 1MB é reservado para sempre:
     *   0x00000 - 0x003FF  IVT do BIOS (1KB)
     *   0x00400 - 0x004FF  BIOS Data Area (256B)
     *   0x07C00 - 0x07DFF  Bootloader (512B)
     *   0x07E00 - 0x0FFFF  Stack e área de trabalho
     *   0x10000 - 0x1FFFF  Onde o kernel foi carregado (0x1000)
     *   0x90000 - 0x9FFFF  Stack do kernel (SP = 0x90000)
     *   0xA0000 - 0xBFFFF  Framebuffer VGA (0xB8000)
     *   0xC0000 - 0xFFFFF  ROM do BIOS
     *
     * A partir de 0x100000 (1MB) temos RAM limpa para usar.
     */
    unsigned int first_free = ADDR_TO_PAGE(0x100000);   /* página 256 */
    unsigned int total      = PAGE_COUNT;                /* página 4096 */

    for (unsigned int i = first_free; i < total; i++) {
        bitmap_clear(i);
        free_pages++;
    }
    /* free_pages = 4096 - 256 = 3840 páginas = 15MB disponíveis */
}

/* pmm_alloc_page — aloca uma página física
 *
 * Escaneia o bitmap procurando o primeiro bit 0 (página livre).
 * Marca como ocupada e retorna o endereço físico.
 *
 * Retorna 0 (NULL) se não houver páginas livres.
 *
 * Complexidade: O(n) no pior caso — varre o bitmap do início.
 * Para kernels mais avançados, usa-se um "next fit" ou buddy system
 * para ser O(1) amortizado. Por ora, O(n) é suficiente.
 */
void* pmm_alloc_page(void) {
    for (int i = 0; i < PAGE_COUNT; i++) {
        if (!bitmap_test(i)) {
            bitmap_set(i);
            free_pages--;
            return PAGE_TO_ADDR(i);   /* retorna endereço físico da página */
        }
    }
    return 0;   /* sem memória disponível */
}

/* pmm_free_page — libera uma página física
 *
 * Recebe o endereço retornado por pmm_alloc_page e marca como livre.
 * Não faz nada se o endereço for inválido ou já estiver livre.
 */
void pmm_free_page(void* addr) {
    unsigned int page = ADDR_TO_PAGE(addr);
    if (page >= PAGE_COUNT) return;           /* endereço fora do range */
    if (!bitmap_test(page)) return;           /* já estava livre */

    bitmap_clear(page);
    free_pages++;
}

/* pmm_free_count — retorna quantas páginas estão livres */
int pmm_free_count(void) {
    return free_pages;
}
