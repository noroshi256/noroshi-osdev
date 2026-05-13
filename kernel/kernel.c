/* kernel.c — Kernel NoroshiOS
 *
 * Sem libc aqui. Tudo que usamos, escrevemos do zero.
 *
 * Etapa 3: VGA (framebuffer de texto 80x25)
 * Etapa 4: IDT + interrupções (timer + teclado)
 * Etapa 5: PMM — gerenciamento de memória física (bitmap allocator)
 */

#include "vga.h"
#include "io.h"
#include "gdt.h"
#include "idt.h"
#include "pmm.h"
#include "paging.h"
#include "sched.h"
#include "vfs.h"
#include "elf.h"

extern void shell_main(void);
extern void idle_task(void);

/* Blob do hello_user.elf embutido no kernel via objcopy -I binary.
 * O linker gera esses símbolos automaticamente a partir do arquivo binário. */
extern unsigned char  _binary_hello_user_elf_start[];
extern unsigned char  _binary_hello_user_elf_end[];

/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 1 — VGA
 *
 * O framebuffer VGA de texto fica em 0xB8000. São 80×25 células,
 * cada uma com 2 bytes: [caractere ASCII][atributo de cor].
 * ═══════════════════════════════════════════════════════════════════ */

#define VGA_ADDRESS 0xB8000
#define VGA_COLS    80
#define VGA_ROWS    25

static volatile unsigned short* vga = (unsigned short*)VGA_ADDRESS;

static int cursor_col = 0;
static int cursor_row = 0;

/* Sincroniza o cursor piscante de hardware com o cursor de software.
 * O CRT controller (porta 0x3D4/0x3D5) controla onde o cursor visível
 * aparece na tela — sem isso, ele fica onde o BIOS o deixou. */
static void vga_update_hw_cursor(void) {
    unsigned short pos = (unsigned short)(cursor_row * VGA_COLS + cursor_col);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (unsigned char)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (unsigned char)(pos >> 8));
}

void vga_clear(void) {
    unsigned char color = make_color(COLOR_GRAY, COLOR_BLACK);
    unsigned short blank = (' ') | (color << 8);
    for (int i = 0; i < VGA_ROWS * VGA_COLS; i++)
        vga[i] = blank;
    cursor_col = 0;
    cursor_row = 0;
    vga_update_hw_cursor();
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
        vga_update_hw_cursor();
        return;
    }
    vga[cursor_row * VGA_COLS + cursor_col] = (unsigned short)c | ((unsigned short)color << 8);
    cursor_col++;
    if (cursor_col >= VGA_COLS) {
        cursor_col = 0;
        cursor_row++;
    }
    if (cursor_row >= VGA_ROWS) vga_scroll();
    vga_update_hw_cursor();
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

/* ── Buffer circular de teclado ──────────────────────────────────────
 *
 * Produtor: isr_keyboard_handler (roda em IRQ1, ring0)
 * Consumidor: sys_read (roda em syscall ring0, com STI ativo)
 *
 * Invariante: head == tail → vazio; (head+1)%SIZE == tail → cheio.
 * Os índices são unsigned int — operações de 32 bits são atômicas em
 * x86, então não precisamos de lock para single-producer/single-consumer.
 */
#define KBUF_SIZE 256
static volatile unsigned char kbuf[KBUF_SIZE];
static volatile unsigned int  kbuf_head = 0;   /* próxima posição de escrita */
static volatile unsigned int  kbuf_tail = 0;   /* próxima posição de leitura */

static void kbuf_push(unsigned char c) {
    unsigned int next = (kbuf_head + 1) % KBUF_SIZE;
    if (next != kbuf_tail)                    /* só enfileira se não estiver cheio */
        kbuf[kbuf_head] = c, kbuf_head = next;
}

static int kbuf_pop(unsigned char *c) {
    if (kbuf_tail == kbuf_head) return 0;     /* vazio */
    *c = kbuf[kbuf_tail];
    kbuf_tail = (kbuf_tail + 1) % KBUF_SIZE;
    return 1;
}

void isr_keyboard_handler(void) {
    unsigned char scancode = inb(0x60);

    if (scancode & 0x80) { pic_eoi(); return; }   /* key release — ignora */

    if (scancode < sizeof(scancode_map)) {
        char c = scancode_map[scancode];
        if (c != 0)
            kbuf_push((unsigned char)c);
    }

    pic_eoi();
}

/* syscall_dispatch — despachante de syscalls
 *
 * Convenção: eax=num, ebx=arg1, ecx=arg2
 * Retorno:   eax (visível em ring3 após iret)
 */
/* fork_copy_address_space — clona todas as páginas user-space do PD pai.
 *
 * Percorre PDEs 4..1023 (>16MB — fora do kernel identity map).
 * Para cada PTE presente, aloca uma página física nova, copia o conteúdo
 * (phys == virt por causa do identity map) e mapeia no PD filho.
 *
 * Retorna o endereço físico do novo PD, ou 0 se o PMM ficar sem memória.
 */
static unsigned int fork_copy_address_space(unsigned int parent_pd) {
    unsigned int child_pd = paging_create_user_pd();
    unsigned int *pd = (unsigned int *)parent_pd;

    for (unsigned int pdi = 4; pdi < 1024; pdi++) {
        if (!(pd[pdi] & PG_PRESENT)) continue;

        unsigned int *pt = (unsigned int *)(pd[pdi] & 0xFFFFF000);

        for (unsigned int pti = 0; pti < 1024; pti++) {
            if (!(pt[pti] & PG_PRESENT)) continue;

            unsigned int src_phys = pt[pti] & 0xFFFFF000;
            unsigned int flags    = pt[pti] & 0xFFF;
            unsigned int virt     = (pdi << 22) | (pti << 12);

            unsigned int dst_phys = (unsigned int)pmm_alloc_page();
            if (!dst_phys) return 0;

            /* Copia 4096 bytes (identity map: phys == virt para toda página PMM) */
            unsigned int *src = (unsigned int *)src_phys;
            unsigned int *dst = (unsigned int *)dst_phys;
            for (int i = 0; i < 1024; i++)
                dst[i] = src[i];

            paging_map_user_page(child_pd, virt, dst_phys, flags);
        }
    }

    return child_pd;
}

/* isr_pagefault_handler — chamado pelo isr_pagefault_stub (INT 0x0E).
 *
 * error_code bits:
 *   bit 0 (P): 0 = página não presente, 1 = violação de proteção
 *   bit 1 (W): 0 = leitura, 1 = escrita
 *   bit 2 (U): 0 = supervisor, 1 = user mode
 *
 * Dois casos tratados:
 *   1. Demand paging: fault dentro do heap da task (HEAP_BASE ≤ addr < heap_end)
 *      e P=0 (página não presente) → aloca e mapeia a página, retoma.
 *   2. Qualquer outra coisa → imprime diagnóstico e mata a task (sched_exit_current).
 */
void isr_pagefault_handler(unsigned int error_code, unsigned int fault_addr) {
    task_t *t = sched_current_task();
    unsigned char col = make_color(COLOR_RED, COLOR_BLACK);

    /* Demand paging: heap não presente */
    if (!(error_code & 1) &&
        fault_addr >= HEAP_BASE && fault_addr < t->heap_end) {
        unsigned int page_virt = fault_addr & ~0xFFFu;
        unsigned int phys = (unsigned int)pmm_alloc_page();
        if (phys) {
            paging_map_user_page(t->page_dir, page_virt, phys, PG_WRITE | PG_USER);
            return;   /* retoma instrução que falhou */
        }
    }

    /* Fault irrecuperável: imprime e mata a task */
    vga_print_ln("[#PF] Page fault!", col);
    vga_print("  addr=", col);
    vga_print_hex(fault_addr, make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print("  err=", col);
    vga_print_hex(error_code, make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print_ln("  → task encerrada", col);
    sched_exit_current();
}

int syscall_dispatch(unsigned int num, unsigned int arg1, unsigned int arg2,
                     unsigned int frame) {
    if (num == 1) {
        /* sys_write: imprime string null-terminated no VGA */
        vga_print((const char*)arg1, make_color(COLOR_WHITE, COLOR_BLACK));
        return 0;
    } else if (num == 2) {
        /* sys_exit: encerra a task atual (TASK_DEAD) e cede a CPU.
         * Não haltar o sistema — outras tasks continuam rodando. */
        sched_exit_current();
        return 0;
    } else if (num == 3) {
        /* sys_read: lê uma linha do teclado para buf[arg1], até arg2-1 chars.
         *
         * Precisamos de STI aqui porque o gate INT 0x80 é interrupt gate
         * (desliga IF automaticamente). Sem STI, o IRQ1 nunca dispara
         * e ficamos em spin loop eterno — deadlock garantido.
         */
        char *buf = (char*)arg1;
        unsigned int max = arg2;
        unsigned int n = 0;

        __asm__ volatile ("sti");   /* habilita IRQs para o teclado poder alimentar kbuf */

        while (n < max - 1) {
            unsigned char c;
            while (!kbuf_pop(&c)) {}   /* spin até chegar um byte no buffer */

            if (c == '\n') break;      /* Enter: fim da linha */
            if (c == 8) {
                if (n > 0) {
                    n--;
                    if (cursor_col > 0) {
                        cursor_col--;
                    } else if (cursor_row > 0) {
                        cursor_row--;
                        cursor_col = VGA_COLS - 1;
                    }
                    unsigned char bscolor = make_color(COLOR_GRAY, COLOR_BLACK);
                    vga[cursor_row * VGA_COLS + cursor_col] = ' ' | ((unsigned short)bscolor << 8);
                    vga_update_hw_cursor();
                }
            } else {
                buf[n++] = c;
                vga_putchar(c, make_color(COLOR_WHITE, COLOR_BLACK));
            }
        }
        buf[n] = '\0';

        __asm__ volatile ("cli");   /* desliga IRQs antes de retornar ao stub */
        return (int)n;
    } else if (num == 4) {
        /* sys_yield: cede a CPU voluntariamente para a próxima task. */
        sched_request_yield();
        return 0;
    } else if (num == 5) {
        /* sys_sleep(ticks): dorme N ticks (~18 ticks/s no PIT padrão). */
        sched_sleep(arg1);
        return 0;
    } else if (num == 6) {
        /* sys_open(name): abre arquivo por nome. Retorna fd ou -1. */
        return vfs_open((const char *)arg1);
    } else if (num == 7) {
        /* sys_create(name): cria arquivo (ou reabre se já existe). Retorna fd ou -1. */
        return vfs_create((const char *)arg1);
    } else if (num == 8) {
        /* sys_fwrite(fd, data): escreve string null-terminated no arquivo. */
        return vfs_write((int)arg1, (const char *)arg2);
    } else if (num == 9) {
        /* sys_fread(fd, buf): lê conteúdo do arquivo em buf. Retorna bytes lidos. */
        return vfs_read((int)arg1, (char *)arg2, MAX_FILESIZE);
    } else if (num == 10) {
        /* sys_list: lista todos os arquivos com nome e tamanho no VGA. */
        unsigned char col = make_color(COLOR_CYAN, COLOR_BLACK);
        int found = 0;
        for (int i = 0; i < MAX_FILES; i++) {
            ramdisk_entry_t *e = vfs_get(i);
            if (e && e->used) {
                vga_print("  [", col);
                vga_print_dec(i, col);
                vga_print("] ", col);
                vga_print(e->name, make_color(COLOR_WHITE, COLOR_BLACK));
                vga_print("  (", col);
                vga_print_dec(e->size, col);
                vga_print_ln(" bytes)", col);
                found = 1;
            }
        }
        if (!found)
            vga_print_ln("  (ramdisk vazio)", make_color(COLOR_GRAY, COLOR_BLACK));
        return 0;
    } else if (num == 11) {
        /* sys_exec(name): carrega ELF do ramdisk e cria uma nova task ring3. */
        int fd = vfs_open((const char *)arg1);
        if (fd < 0) return -1;
        ramdisk_entry_t *e = vfs_get(fd);
        if (!e || !e->used) return -1;
        unsigned int pd, entry;
        if (elf_load((const unsigned char *)e->data, e->size, &pd, &entry) < 0) return -1;
        sched_add_task_with_pd(entry, pd);
        return 0;
    } else if (num == 13) {
        /* sys_fork(): clona o processo atual.
         *
         * `frame` aponta para o frame PUSHA na kernel stack do pai:
         *   f[0]=EDI f[1]=ESI f[2]=EBP f[3]=ESP_junk f[4]=EBX
         *   f[5]=EDX f[6]=ECX f[7]=EAX
         *   f[8]=EIP3 f[9]=CS3 f[10]=EFLAGS3 f[11]=ESP3 f[12]=SS3
         *
         * O filho recebe uma cópia do espaço de endereçamento e começa
         * no mesmo EIP3, mas com EAX=0 (convenção Unix: fork retorna 0
         * ao filho e o PID ao pai).
         */
        task_t *parent = sched_current_task();

        unsigned int child_pd = fork_copy_address_space(parent->page_dir);
        if (!child_pd) return -1;

        unsigned int *f = (unsigned int *)frame;

        /* Monta o kernel stack do filho — idêntico ao frame do pai, mas EAX=0 */
        unsigned int *kstack = (unsigned int *)pmm_alloc_page();
        unsigned int kstack_top = (unsigned int)kstack + 4096;

        unsigned int *sp = (unsigned int *)kstack_top;
        *--sp = f[12];   /* SS3     */
        *--sp = f[11];   /* ESP3    */
        *--sp = f[10];   /* EFLAGS3 */
        *--sp = f[9];    /* CS3     */
        *--sp = f[8];    /* EIP3    */
        *--sp = 0;       /* EAX = 0 (filho recebe 0) */
        *--sp = f[6];    /* ECX */
        *--sp = f[5];    /* EDX */
        *--sp = f[4];    /* EBX */
        *--sp = 0;       /* ESP_junk (popa pula) */
        *--sp = f[2];    /* EBP */
        *--sp = f[1];    /* ESI */
        *--sp = f[0];    /* EDI */

        int child_id = sched_add_fork_task(child_pd, (unsigned int)sp,
                                           kstack_top, parent->heap_end);
        return child_id;   /* pai recebe PID do filho */
    } else if (num == 12) {
        /* sys_brk(new_end): avança o break do heap — alocação lazy.
         *
         * Não mapeia páginas aqui. O page fault handler aloca cada página
         * na primeira vez que o processo acessa o endereço (demand paging).
         *
         * Se new_end == 0: devolve heap_end atual (consulta o break).
         * Se new_end <= heap_end: retorna heap_end sem fazer nada.
         * Se new_end > USER_STACK_TOP - 4096: rejeita (evita colidir com a stack).
         */
        task_t *t = sched_current_task();
        if (arg1 == 0)
            return (int)t->heap_end;
        if (arg1 <= t->heap_end)
            return (int)t->heap_end;
        if (arg1 >= USER_STACK_TOP - 4096)
            return -1;
        t->heap_end = arg1;
        return (int)arg1;
    }
    return -1;
}


/* ═══════════════════════════════════════════════════════════════════
 * SEÇÃO 4 — KERNEL MAIN
 * ═══════════════════════════════════════════════════════════════════ */

void kernel_main(void) {
    vga_clear();

    vga_print_ln("==============================", make_color(COLOR_CYAN,  COLOR_BLACK));
    vga_print_ln("   NoroshiOS v0.4 - Kernel    ", make_color(COLOR_WHITE, COLOR_BLACK));
    vga_print_ln("==============================", make_color(COLOR_CYAN,  COLOR_BLACK));
    vga_putchar('\n', 0);

    /* ── GDT ── */
    gdt_init();
    vga_print_ln("[GDT] OK  (ring3 + TSS carregados)", make_color(COLOR_GREEN, COLOR_BLACK));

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

    /* ── VFS / Ramdisk (etapa 12) ── */
    vfs_init();
    vga_print_ln("[VFS]  Ramdisk inicializado (8 slots x 4KB)", make_color(COLOR_GREEN, COLOR_BLACK));

    /* ── Pré-carrega o ELF de hello_user no ramdisk (etapa 15) ──
     *
     * O blob _binary_hello_user_elf_* foi embutido pelo objcopy em tempo
     * de compilação. Armazenamos no ramdisk para que o shell possa executar
     * "exec hello.elf" sem precisar de disco ou rede.
     *
     * vfs_write_bin é necessário porque ELF tem bytes '\0' internos —
     * vfs_write usaria kstrlen e truncaria o arquivo no primeiro null. */
    unsigned int elf_blob_size = (unsigned int)(
        _binary_hello_user_elf_end - _binary_hello_user_elf_start);
    int elf_fd = vfs_create("hello.elf");
    if (elf_fd >= 0) {
        vfs_write_bin(elf_fd, _binary_hello_user_elf_start, elf_blob_size);
        vga_print    ("[VFS]  hello.elf carregado: ", make_color(COLOR_GREEN, COLOR_BLACK));
        vga_print_dec(elf_blob_size, make_color(COLOR_WHITE, COLOR_BLACK));
        vga_print_ln (" bytes", make_color(COLOR_GRAY, COLOR_BLACK));
    }
    vga_putchar('\n', 0);

#ifdef KTEST
    /* Modo teste: roda a suíte de ktest e encerra QEMU via isa-debug-exit.
     * Não chega no scheduler — testes rodam em ring0, sem multitasking. */
    extern void ktest_run(void);
    ktest_run();
    __builtin_unreachable();
#endif

    /* ── Scheduler + Ring 3 (etapa 10: multitasking) ── */
    vga_print_ln("[SCHED] Inicializando scheduler round-robin...", make_color(COLOR_CYAN, COLOR_BLACK));

    sched_init();

    /* Task 0: shell interativo — stack privado é alocado dentro de sched_add_task */
    sched_add_task((unsigned int)shell_main);
    vga_print    ("[SCHED] task 0: shell_main  entry=", make_color(COLOR_GRAY,  COLOR_BLACK));
    vga_print_hex((unsigned int)shell_main,             make_color(COLOR_WHITE, COLOR_BLACK));
    vga_putchar('\n', 0);

    /* Task 1: idle — roda em ring3, nunca termina, prova o context switch */
    sched_add_task((unsigned int)idle_task);
    vga_print    ("[SCHED] task 1: idle_task   entry=", make_color(COLOR_GRAY,  COLOR_BLACK));
    vga_print_hex((unsigned int)idle_task,              make_color(COLOR_WHITE, COLOR_BLACK));
    vga_putchar('\n', 0);

    /* IDT carregada sem STI — interrupções ativadas pelo IRET de sched_start
     * (que restaura EFLAGS=0x202, IF=1). Isso evita IRQ0 prematuro. */
    idt_init();

    vga_print_ln("[SCHED] Iniciando task 0 via IRET...", make_color(COLOR_GREEN, COLOR_BLACK));

    /* Nunca retorna: restaura contexto da task 0 e salta para ring3. */
    sched_start();
}
