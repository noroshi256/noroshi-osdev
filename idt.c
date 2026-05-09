/* idt.c — Interrupt Descriptor Table + PIC 8259A setup
 *
 * Três responsabilidades:
 *   1. Definir a estrutura da IDT (256 gate descriptors de 8 bytes cada)
 *   2. Remapear o PIC para que IRQs não conflitem com exceções da CPU
 *   3. Registrar nossos handlers e carregar a IDT via LIDT
 */

/* ── Estrutura de um Gate Descriptor (8 bytes) ─────────────────────────
 *
 * Cada entrada da IDT descreve um "portão" para um handler de interrupção.
 * Layout dos 8 bytes:
 *
 *  31                16 15                  0
 *  ┌──────────────────┬──────────────────────┐  bytes 0-3
 *  │  selector (16b)  │  offset_low (16b)    │
 *  ├────────┬─────────┼──────────────────────┤  bytes 4-7
 *  │ offset │type_attr│   reserved (8b=0)    │
 *  │ high   │  (8b)   │                      │
 *  └────────┴─────────┴──────────────────────┘
 *
 *  offset = endereço do handler (low 16 bits + high 16 bits)
 *  selector = seletor do segmento de código (0x08 = nosso code segment na GDT)
 *  type_attr = tipo do gate:
 *    bit 7   (P)    = 1 → gate presente (válido)
 *    bits 6-5 (DPL) = 00 → ring 0 (kernel)
 *    bit 4   (S)    = 0 → system gate
 *    bits 3-0(Type) = 1110 → 32-bit interrupt gate
 *    → 0x8E = 10001110b
 */
struct idt_entry {
    unsigned short offset_low;   /* bits  0-15  do endereço do handler */
    unsigned short selector;     /* seletor de segmento de código (0x08) */
    unsigned char  reserved;     /* sempre zero — reservado pela Intel */
    unsigned char  type_attr;    /* P=1, DPL=00, S=0, Type=1110 → 0x8E */
    unsigned short offset_high;  /* bits 16-31 do endereço do handler */
} __attribute__((packed));       /* packed: sem padding entre campos */

/* Estrutura do IDTR — o que a instrução LIDT recebe
 *
 * A CPU lê 6 bytes: 2 bytes de limite + 4 bytes de endereço base.
 * É exatamente o mesmo formato do GDTR que fizemos no bootloader.
 */
struct idt_ptr {
    unsigned short limit;   /* sizeof(idt) - 1 */
    unsigned int   base;    /* endereço do array idt[] na memória */
} __attribute__((packed));

#define IDT_ENTRIES   256
#define INT_GATE      0x8E   /* P=1, DPL=00 → só hardware/ring0 dispara */
#define SYSCALL_GATE  0xEE   /* P=1, DPL=11 → ring3 pode usar "int 0x80" */

/* A tabela em si — 256 entradas × 8 bytes = 2048 bytes */
static struct idt_entry idt[IDT_ENTRIES];
static struct idt_ptr   idtr;

/* Stubs declarados em isr.asm — o linker vai resolver os endereços */
extern void isr_timer_stub(void);
extern void isr_keyboard_stub(void);
extern void isr_syscall_stub(void);

/* ── Port I/O ────────────────────────────────────────────────────────
 *
 * O x86 tem um espaço de endereços separado para I/O (não é memória).
 * Acessamos via instruções especiais: IN (lê) e OUT (escreve).
 * O PIC, teclado e outros dispositivos vivem nesse espaço.
 *
 * outb(port, value) → escreve 1 byte na porta
 * inb(port)         → lê 1 byte da porta
 *
 * "Nd" na constraint = porta como constante ou registro DX.
 */
static inline void outb(unsigned short port, unsigned char val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline unsigned char inb(unsigned short port) {
    unsigned char ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* ── PIC 8259A — remapeamento ────────────────────────────────────────
 *
 * O BIOS configura o PIC com este mapeamento:
 *   IRQ 0-7  → INT 0x08-0x0F   ← PROBLEMA: CPU usa 0x08-0x1F para exceções!
 *                                  0x08 = double fault, 0x0D = GPF, etc.
 *
 * Nossa solução: remapear para zona livre:
 *   IRQ 0-7  → INT 0x20-0x27
 *   IRQ 8-15 → INT 0x28-0x2F
 *
 * O protocolo de init do 8259A usa 4 palavras ICW enviadas em sequência.
 * Portas do PIC master: 0x20 (comando), 0x21 (dados/máscara)
 * Portas do PIC slave:  0xA0 (comando), 0xA1 (dados/máscara)
 */
static void pic_remap(void) {
    /* ICW1: inicia a sequência de inicialização
     *   0x11 = 00010001b
     *   bit 4 (INIT) = 1   → inicializa
     *   bit 3 (LTIM) = 0   → edge triggered
     *   bit 0 (IC4)  = 1   → ICW4 será enviado
     */
    outb(0x20, 0x11);   /* master PIC — porta de comando */
    outb(0xA0, 0x11);   /* slave  PIC — porta de comando */

    /* ICW2: novo offset dos vetores de interrupção */
    outb(0x21, 0x20);   /* master: IRQ0 → INT 0x20 (timer) */
    outb(0xA1, 0x28);   /* slave:  IRQ8 → INT 0x28 */

    /* ICW3: configuração de cascata (como master e slave se conectam)
     * Master: bit 2 setado = slave está conectado na linha IRQ2
     * Slave:  valor 2 = sua identidade de cascata é 2
     */
    outb(0x21, 0x04);   /* master: slave em IRQ2 (0b00000100) */
    outb(0xA1, 0x02);   /* slave:  identidade de cascata = 2 */

    /* ICW4: modo de operação
     * 0x01 = modo 8086/88 (não modo MCS-80/85)
     */
    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    /* OCW1: máscara de IRQs — 0 = habilitado, 1 = bloqueado
     * Habilitamos apenas IRQ0 (timer) e IRQ1 (teclado).
     * 0b11111100 = bits 0 e 1 em 0 (ON), resto em 1 (OFF)
     */
    outb(0x21, 0b11111100);   /* master: IRQ0 e IRQ1 ativos */
    outb(0xA1, 0xFF);          /* slave: tudo mascarado (não usamos ainda) */
}

/* ── IDT setup ───────────────────────────────────────────────────────*/

static void idt_set_gate(int n, unsigned int handler, unsigned char type) {
    idt[n].offset_low  = handler & 0xFFFF;
    idt[n].selector    = 0x08;                      /* code segment da nossa GDT */
    idt[n].reserved    = 0;
    idt[n].type_attr   = type;
    idt[n].offset_high = (handler >> 16) & 0xFFFF;
}

/* idt_init — configura e ativa a IDT completa */
void idt_init(void) {
    /* 1. Zera a IDT inteira — garante que gates não configurados
     *    têm P=0 (not present). Se um deles for acionado, a CPU
     *    gera #GP em vez de pular para lixo na memória.
     */
    for (int i = 0; i < IDT_ENTRIES; i++) {
        idt[i].offset_low  = 0;
        idt[i].selector    = 0;
        idt[i].reserved    = 0;
        idt[i].type_attr   = 0;   /* P=0 → not present */
        idt[i].offset_high = 0;
    }

    /* 2. Remapeia o PIC ANTES de registrar qualquer handler
     *    (se vier uma interrupção antes do remap, teremos conflito)
     */
    pic_remap();

    /* 3. Registra os handlers:
     *    IRQ0 → INT 0x20 → timer
     *    IRQ1 → INT 0x21 → teclado
     */
    idt_set_gate(0x20, (unsigned int)isr_timer_stub,    INT_GATE);
    idt_set_gate(0x21, (unsigned int)isr_keyboard_stub, INT_GATE);
    /* INT 0x80: DPL=3 para que ring3 possa disparar sem #GP */
    idt_set_gate(0x80, (unsigned int)isr_syscall_stub,  SYSCALL_GATE);

    /* 4. Aponta IDTR para nossa tabela e carrega com LIDT
     *    Após isso, a CPU já sabe onde buscar os handlers.
     *    Mas interrupções ainda estão DESABILITADAS (flag IF=0).
     */
    idtr.limit = sizeof(idt) - 1;
    idtr.base  = (unsigned int)idt;
    __asm__ volatile ("lidt (%0)" : : "r"(&idtr));

    /* 5. Habilita interrupções — seta o bit IF no EFLAGS
     *    A partir daqui, o timer e teclado podem interromper a CPU.
     */
    __asm__ volatile ("sti");
}
