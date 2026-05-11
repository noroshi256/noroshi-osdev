/* gdt.c — GDT estendida: ring 3 + TSS
 *
 * Nossa GDT original (no bootloader) tinha 3 entradas (null, code r0, data r0).
 * Aqui recriamos a GDT em C com 6 entradas e a recarregamos via LGDT.
 *
 * Por que recriar em C e não modificar a do bootloader?
 * Controle e clareza — em C podemos calcular endereços de structs
 * dinamicamente (essencial para o TSS descriptor, que aponta para uma struct).
 */

/* ── Formato de um descriptor de 8 bytes ───────────────────────────
 *
 *  63      56 55   52 51  48 47      40 39    32
 *  ┌──────────┬───────┬──────┬──────────┬────────┐
 *  │ base[31:24]│ flags │lim[19│  access  │base[23:16]│
 *  └──────────┴───────┴──────┴──────────┴────────┘
 *  31      16   15                                0
 *  ┌──────────┬──────────────────────────────────┐
 *  │ base[15:0] │          limit[15:0]            │
 *  └──────────┴──────────────────────────────────┘
 *
 * access byte (para segmentos código/dados, S=1):
 *   bit 7 (P)    = Present
 *   bits 6-5 (DPL) = privilege level (0 = ring0, 3 = ring3)
 *   bit 4 (S)    = 1 (não é system descriptor)
 *   bit 3 (E)    = 1=code, 0=data
 *   bit 2 (DC)   = 0 (não conforming / grows up)
 *   bit 1 (RW)   = 1 (readable/writable)
 *   bit 0 (A)    = 0 (not accessed)
 *
 *   ring0 code: 10011010b = 0x9A
 *   ring0 data: 10010010b = 0x92
 *   ring3 code: 11111010b = 0xFA  (DPL=11)
 *   ring3 data: 11110010b = 0xF2  (DPL=11)
 *
 * flags nibble (bits 7-4 do byte 6):
 *   bit 7 (G)  = 1: limit em unidades de 4KB → limit 0xFFFFF = 4GB
 *   bit 6 (DB) = 1: segmento 32-bit
 *   bits 5-4   = 0
 *   → 0xC (para segmentos de 4GB, 32-bit)
 */
struct gdt_entry {
    unsigned short limit_low;
    unsigned short base_low;
    unsigned char  base_mid;
    unsigned char  access;
    unsigned char  granularity;    /* [7:4] flags, [3:0] limit[19:16] */
    unsigned char  base_high;
} __attribute__((packed));

struct gdt_ptr {
    unsigned short limit;
    unsigned int   base;
} __attribute__((packed));

/* ── TSS — Task State Segment ───────────────────────────────────────
 *
 * Estrutura usada pelo hardware para transições de privilege level.
 * Quando ring3 → ring0 (syscall/interrupt), a CPU lê esp0 e ss0
 * daqui para saber onde montar a stack do kernel.
 *
 * Só precisamos preencher esp0 e ss0. O resto pode ser zero.
 */
struct tss_entry {
    unsigned int  link;               /* link para TSS anterior (hardware task switch, não usamos) */
    unsigned int  esp0;               /* ← stack pointer do kernel para ring3→ring0 */
    unsigned int  ss0;                /* ← stack segment do kernel = 0x10 */
    unsigned int  esp1, ss1;
    unsigned int  esp2, ss2;
    unsigned int  cr3, eip, eflags;
    unsigned int  eax, ecx, edx, ebx, esp, ebp, esi, edi;
    unsigned int  es, cs, ss, ds, fs, gs;
    unsigned int  ldt;
    unsigned short trap;
    unsigned short iomap_base;        /* offset do I/O permission bitmap; sizeof(tss) = sem bitmap */
} __attribute__((packed));

#define GDT_ENTRIES 6

static struct gdt_entry gdt[GDT_ENTRIES];
static struct gdt_ptr   gdtr;
static struct tss_entry tss;

/* Stack dedicada para o kernel quando recebe interrupção vindo de ring3.
 * O TSS aponta para o TOPO dessa stack (stack cresce para baixo). */
static unsigned char kernel_irq_stack[4096];

static void gdt_set_entry(int i, unsigned int base, unsigned int limit,
                           unsigned char access, unsigned char flags) {
    gdt[i].limit_low   = limit & 0xFFFF;
    gdt[i].base_low    = base  & 0xFFFF;
    gdt[i].base_mid    = (base  >> 16) & 0xFF;
    gdt[i].access      = access;
    /* granularity: flags nos 4 bits altos + limit[19:16] nos 4 bits baixos */
    gdt[i].granularity = ((flags & 0xF) << 4) | ((limit >> 16) & 0xF);
    gdt[i].base_high   = (base >> 24) & 0xFF;
}

void gdt_init(void) {
    /* Index 0: Null — obrigatório; CPU trava se qualquer segmento apontar aqui */
    gdt_set_entry(0, 0, 0,       0x00, 0x0);

    /* Index 1: Code ring 0  —  seletor = 0x08 */
    gdt_set_entry(1, 0, 0xFFFFF, 0x9A, 0xC);

    /* Index 2: Data ring 0  —  seletor = 0x10 */
    gdt_set_entry(2, 0, 0xFFFFF, 0x92, 0xC);

    /* Index 3: Code ring 3  —  seletor = 0x18, usado com RPL=3: 0x1B */
    gdt_set_entry(3, 0, 0xFFFFF, 0xFA, 0xC);

    /* Index 4: Data ring 3  —  seletor = 0x20, usado com RPL=3: 0x23 */
    gdt_set_entry(4, 0, 0xFFFFF, 0xF2, 0xC);

    /* Index 5: TSS descriptor — seletor = 0x28
     *
     * access = 0x89 = 10001001b:
     *   P=1, DPL=00, S=0 (system descriptor!), Type=1001 (32-bit TSS available)
     * flags = 0x0: G=0 (limit em bytes, não em 4KB)
     */
    unsigned int tss_base  = (unsigned int)&tss;
    unsigned int tss_limit = sizeof(tss) - 1;
    gdt_set_entry(5, tss_base, tss_limit, 0x89, 0x0);

    /* ── Configura a TSS ─────────────────────────────────────────────
     *
     * Zero tudo primeiro (campos não usados devem ser 0).
     */
    {
        unsigned char* p = (unsigned char*)&tss;
        for (int i = 0; i < (int)sizeof(tss); i++) p[i] = 0;
    }

    /* esp0: topo da nossa stack dedicada para interrupções de ring3.
     * Quando ring3 faz int 0x80, a CPU troca ESP para este valor
     * e começa a empilhar o frame de interrupção aqui. */
    tss.esp0 = (unsigned int)(kernel_irq_stack + sizeof(kernel_irq_stack));
    tss.ss0  = 0x10;          /* ring 0 data segment */

    /* iomap_base = sizeof(tss): diz à CPU que não há I/O bitmap.
     * Resultado: ring3 não pode usar IN/OUT em nenhuma porta. */
    tss.iomap_base = sizeof(tss);

    /* ── Recarrega a GDT ─────────────────────────────────────────────
     *
     * Depois de LGDT, os registradores de segmento (CS, DS, ...) ainda
     * apontam para os descriptors antigos do bootloader. Precisamos
     * recarregá-los com os novos seletores.
     *
     * DS/ES/FS/GS/SS: simples "mov ax, 0x10" resolve.
     *
     * CS: não pode ser carregado com MOV. A única forma é um far jump
     * (que muda CS e EIP simultaneamente). Usamos o truque:
     *   push CS_seletor       ← 0x08
     *   push endereço_label   ← continua aqui
     *   lret (far return)     ← pop EIP, pop CS → flush do pipeline
     */
    gdtr.limit = sizeof(gdt) - 1;
    gdtr.base  = (unsigned int)gdt;

    __asm__ volatile (
        "lgdt (%0)        \n"   /* carrega nova GDT */
        "mov $0x10, %%ax  \n"   /* ring 0 data segment */
        "mov %%ax, %%ds   \n"
        "mov %%ax, %%es   \n"
        "mov %%ax, %%fs   \n"
        "mov %%ax, %%gs   \n"
        "mov %%ax, %%ss   \n"
        "push $0x08       \n"   /* novo CS = ring 0 code */
        "push $1f         \n"   /* endereço de retorno = label 1 */
        "lret             \n"   /* far return: pop EIP, pop CS → CS = 0x08 */
        "1:               \n"   /* execução continua aqui com CS correto */
        : : "r"(&gdtr) : "ax", "memory"
    );

    /* LTR (Load Task Register) — registra qual entrada da GDT é a TSS.
     * A CPU usa isso para saber onde buscar esp0/ss0 nas transições de ring. */
    __asm__ volatile ("ltr %%ax" : : "a"((unsigned short)0x28));
}

/* tss_set_esp0 — atualiza a kernel stack usada na próxima entrada em ring0.
 *
 * Chamado pelo scheduler a cada context switch: cada task tem sua própria
 * kernel stack, então TSS.esp0 deve apontar para o topo da stack da task
 * ATUAL antes que ela retorne para ring3. Sem isso, a próxima interrupção
 * vinda de ring3 usaria a kernel stack errada e corromperia outro contexto.
 */
void tss_set_esp0(unsigned int esp0) {
    tss.esp0 = esp0;
}
