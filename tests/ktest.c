/* ktest.c — Runner + suítes de teste do kernel NoroshiOS.
 *
 * Compilado SOMENTE em modo -DKTEST.  Em build normal, o linker nem
 * inclui este objeto (o Makefile decide os objetos por modo).
 *
 * Estratégia de cada teste:
 *   - Funções puras, sem side-effects entre si quando possível
 *   - Quando há side-effect (alocar páginas do PMM), liberamos no fim
 *   - Não rodam dentro de ring3 — ktest_run() é chamado de kernel_main,
 *     antes do scheduler.  Tudo executa em ring0 com IF=0.
 */

#include "ktest.h"
#include "qemu.h"
#include "io.h"
#include "vga.h"
#include "pmm.h"
#include "paging.h"
#include "vfs.h"
#include "sched.h"

/* Símbolos do kernel.c — não estão em vfs.h/sched.h porque são privados
 * ao caminho de exceção/interrupção, mas testes precisam chamar direto. */
extern int syscall_dispatch(unsigned int num, unsigned int arg1, unsigned int arg2,
                            unsigned int frame);
extern int yield_pending;

/* ═══════════════════════════════════════════════════════════════════
 * I/O — VGA já existe; só precisamos do COM1 pra CI.
 * ═══════════════════════════════════════════════════════════════════ */

#define COM1 0x3F8

static void serial_init(void) {
    /* Sequência clássica de inicialização do UART 16550:
     *   DLAB=1 → escreve divisor → DLAB=0 → modo 8N1 → habilita FIFO.
     * Velocidade 38400 baud (divisor 3, baseclock 115200).
     */
    outb(COM1 + 1, 0x00);   /* desabilita IRQs do UART */
    outb(COM1 + 3, 0x80);   /* DLAB=1: próximas escritas viram divisor */
    outb(COM1 + 0, 0x03);   /* divisor LSB = 3 */
    outb(COM1 + 1, 0x00);   /* divisor MSB = 0 */
    outb(COM1 + 3, 0x03);   /* 8 bits, sem paridade, 1 stop bit; DLAB=0 */
    outb(COM1 + 2, 0xC7);   /* habilita FIFO, limpa filas */
}

static void serial_putc(char c) {
    /* Bit 5 do LSR (Line Status Register) = "transmit holding empty".
     * Espera estar livre antes de mandar o byte — senão sobrescreve. */
    while ((inb(COM1 + 5) & 0x20) == 0) {}
    outb(COM1, (unsigned char)c);
}

static void serial_puts(const char *s) {
    while (*s) serial_putc(*s++);
}

/* ═══════════════════════════════════════════════════════════════════
 * Logging dual: VGA + serial.
 * ═══════════════════════════════════════════════════════════════════ */

int ktest_total          = 0;
int ktest_failed         = 0;
int ktest_current_failed = 0;

/* make_color é macro em vga.h; vga_print/dec/hex já declaradas no header. */

void ktest_log(const char *s) {
    vga_print(s, make_color(COLOR_GRAY, COLOR_BLACK));
    serial_puts(s);
}

void ktest_log_dec(unsigned int n) {
    /* Reaproveita vga_print_dec; pra serial, replicamos o algoritmo. */
    vga_print_dec(n, make_color(COLOR_WHITE, COLOR_BLACK));
    if (n == 0) { serial_putc('0'); return; }
    char buf[10]; int i = 0;
    while (n > 0) { buf[i++] = '0' + (n % 10); n /= 10; }
    while (i--) serial_putc(buf[i]);
}

void ktest_log_hex(unsigned int n) {
    vga_print_hex(n, make_color(COLOR_WHITE, COLOR_BLACK));
    const char hex[] = "0123456789ABCDEF";
    serial_puts("0x");
    for (int i = 7; i >= 0; i--)
        serial_putc(hex[(n >> (i * 4)) & 0xF]);
}

void ktest_begin(const char *name) {
    ktest_total++;
    ktest_current_failed = 0;
    ktest_log("  [");
    ktest_log_dec(ktest_total);
    ktest_log("] ");
    ktest_log(name);
    ktest_log("\n");
}

void ktest_end(void) {
    if (ktest_current_failed == 0)
        ktest_log("    PASS\n");
    /* Falhas já foram impressas pelas macros — não precisamos de "FAIL" extra */
}

/* ═══════════════════════════════════════════════════════════════════
 * SUÍTE 1 — PMM (Physical Memory Manager)
 * ═══════════════════════════════════════════════════════════════════ */

static void suite_pmm(void) {
    ktest_log("\n[SUITE] PMM\n");

    TEST("alloc returns non-null, 4KB-aligned")
        void *p = pmm_alloc_page();
        KTEST_ASSERT(p != 0, "alloc returned NULL");
        KTEST_ASSERT(((unsigned int)p & 0xFFF) == 0, "address not page-aligned");
        pmm_free_page(p);
    END

    TEST("two allocs return different addresses")
        void *a = pmm_alloc_page();
        void *b = pmm_alloc_page();
        KTEST_ASSERT_NE(a, b, "alloc returned the same page twice");
        pmm_free_page(a);
        pmm_free_page(b);
    END

    TEST("free restores page count")
        int before = pmm_free_count();
        void *p = pmm_alloc_page();
        KTEST_ASSERT_EQ(pmm_free_count(), before - 1, "count did not decrease by 1");
        pmm_free_page(p);
        KTEST_ASSERT_EQ(pmm_free_count(), before, "count did not restore after free");
    END

    TEST("alloc 100 pages then free all")
        int before = pmm_free_count();
        void *pages[100];
        for (int i = 0; i < 100; i++) {
            pages[i] = pmm_alloc_page();
            KTEST_ASSERT(pages[i] != 0, "alloc failed mid-loop");
        }
        KTEST_ASSERT_EQ(pmm_free_count(), before - 100, "count off after 100 allocs");
        for (int i = 0; i < 100; i++) pmm_free_page(pages[i]);
        KTEST_ASSERT_EQ(pmm_free_count(), before, "count off after 100 frees");
    END
}

/* ═══════════════════════════════════════════════════════════════════
 * SUÍTE 2 — Paging (etapa 13: PDs por processo)
 * ═══════════════════════════════════════════════════════════════════ */

#define PDE_PRESENT 1

static void suite_paging(void) {
    ktest_log("\n[SUITE] Paging\n");

    TEST("create_user_pd returns aligned non-null PD")
        unsigned int pd = paging_create_user_pd();
        KTEST_ASSERT(pd != 0, "create_user_pd returned 0");
        KTEST_ASSERT_EQ(pd & 0xFFF, 0, "PD not 4KB-aligned");
    END

    TEST("new PD has 4 kernel PDEs present")
        unsigned int *pd = (unsigned int *)paging_create_user_pd();
        for (int i = 0; i < 4; i++) {
            KTEST_ASSERT((pd[i] & PDE_PRESENT) != 0, "kernel PDE missing P=1");
        }
    END

    TEST("new PD zeroes entries 4..1023")
        unsigned int *pd = (unsigned int *)paging_create_user_pd();
        int nonzero = 0;
        for (int i = 4; i < 1024; i++)
            if (pd[i] != 0) nonzero++;
        KTEST_ASSERT_EQ(nonzero, 0, "user-area entries should be zero");
    END

    TEST("two PDs at different addresses but share kernel PTs")
        unsigned int *a = (unsigned int *)paging_create_user_pd();
        unsigned int *b = (unsigned int *)paging_create_user_pd();
        KTEST_ASSERT_NE(a, b, "got same PD twice");
        /* Os 4 PDEs do kernel devem APONTAR pras mesmas PTs (compartilhadas):
         * comparamos só os bits de endereço (alto 20), ignorando flags. */
        for (int i = 0; i < 4; i++) {
            KTEST_ASSERT_EQ(a[i] & 0xFFFFF000, b[i] & 0xFFFFF000,
                            "kernel PT not shared between PDs");
        }
    END

    TEST("map_user_page isola memoria entre PDs (etapa 14)")
        /* Cria 2 PDs, aloca 2 paginas fisicas, mapeia o MESMO virt em
         * cada PD apontando pra phys diferentes.  Depois troca CR3 e
         * confirma que cada PD enxerga seu proprio conteudo. */
        unsigned int pd_a = paging_create_user_pd();
        unsigned int pd_b = paging_create_user_pd();
        unsigned int phys_a = (unsigned int)pmm_alloc_page();
        unsigned int phys_b = (unsigned int)pmm_alloc_page();
        KTEST_ASSERT_NE(phys_a, phys_b, "PMM devolveu mesma pagina");

        const unsigned int V = 0xBFFFF000;
        paging_map_user_page(pd_a, V, phys_a, PG_WRITE | PG_USER);
        paging_map_user_page(pd_b, V, phys_b, PG_WRITE | PG_USER);

        unsigned int saved_cr3 = paging_get_cr3();

        /* PD-A: escreve magic no virt V */
        __asm__ volatile ("mov %0, %%cr3" : : "r"(pd_a) : "memory");
        *(volatile unsigned int *)V = 0xCAFEBABE;

        /* PD-B: escreve OUTRO magic no MESMO virt V */
        __asm__ volatile ("mov %0, %%cr3" : : "r"(pd_b) : "memory");
        *(volatile unsigned int *)V = 0xDEADBEEF;

        /* Volta pra PD-A e confirma que CAFEBABE sobreviveu —
         * a escrita do PD-B foi pra OUTRA pagina fisica. */
        __asm__ volatile ("mov %0, %%cr3" : : "r"(pd_a) : "memory");
        unsigned int seen_a = *(volatile unsigned int *)V;

        __asm__ volatile ("mov %0, %%cr3" : : "r"(pd_b) : "memory");
        unsigned int seen_b = *(volatile unsigned int *)V;

        __asm__ volatile ("mov %0, %%cr3" : : "r"(saved_cr3) : "memory");

        KTEST_ASSERT_EQ(seen_a, 0xCAFEBABE, "PD-A nao manteve seu valor");
        KTEST_ASSERT_EQ(seen_b, 0xDEADBEEF, "PD-B nao manteve seu valor");
    END
}

/* ═══════════════════════════════════════════════════════════════════
 * SUÍTE 3 — VFS / ramdisk
 * ═══════════════════════════════════════════════════════════════════ */

static int streq(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == *b;
}

static void suite_vfs(void) {
    ktest_log("\n[SUITE] VFS\n");

    /* Reinicia o ramdisk pra ter estado limpo (isolamento entre suítes). */
    vfs_init();

    TEST("create returns valid fd")
        int fd = vfs_create("test1");
        KTEST_ASSERT(fd >= 0, "create returned negative");
    END

    TEST("write then read round-trips")
        int fd = vfs_create("test2");
        const char *msg = "hello world";
        int written = vfs_write(fd, msg);
        KTEST_ASSERT_EQ(written, 11, "write returned wrong byte count");

        char buf[64];
        int n = vfs_read(fd, buf, sizeof(buf));
        KTEST_ASSERT_EQ(n, 11, "read returned wrong byte count");
        buf[n] = 0;
        KTEST_ASSERT(streq(buf, msg), "data did not round-trip");
    END

    TEST("open finds existing file, missing returns -1")
        vfs_create("findme");
        int fd1 = vfs_open("findme");
        int fd2 = vfs_open("nonexistent_____");
        KTEST_ASSERT(fd1 >= 0, "open did not find existing file");
        KTEST_ASSERT_EQ(fd2, (unsigned int)-1, "open found a file that should not exist");
    END
}

/* ═══════════════════════════════════════════════════════════════════
 * SUÍTE 4 — Scheduler (estado interno, sem rodar context switch)
 *
 * Não executamos sched_start nem deixamos timer disparar — testes rodam
 * em ring0 com IF=0.  Só inspecionamos o estado que sched_add_task /
 * sched_sleep / sched_request_yield deixam visível via accessors.
 * ═══════════════════════════════════════════════════════════════════ */

static void suite_sched(void) {
    ktest_log("\n[SUITE] Scheduler\n");

    /* Reset limpo — não libera páginas anteriores (leak controlado em testes). */
    sched_init();

    TEST("init zera task_count")
        KTEST_ASSERT_EQ(sched_task_count(), 0, "task_count != 0 apos init");
    END

    TEST("add_task incrementa contador")
        /* Endereços fictícios — não vamos executar essas tasks. */
        sched_add_task(0x1000);
        KTEST_ASSERT_EQ(sched_task_count(), 1, "1a task nao contou");
        sched_add_task(0x2000);
        KTEST_ASSERT_EQ(sched_task_count(), 2, "2a task nao contou");
    END

    TEST("cada task tem page_dir e kernel stack unicos")
        task_t *t0 = sched_get_task(0);
        task_t *t1 = sched_get_task(1);
        KTEST_ASSERT(t0 != 0 && t1 != 0, "get_task retornou NULL");
        KTEST_ASSERT_NE(t0->page_dir, 0, "task 0 page_dir == 0");
        KTEST_ASSERT_NE(t1->page_dir, 0, "task 1 page_dir == 0");
        KTEST_ASSERT_NE(t0->page_dir, t1->page_dir, "PDs compartilhados!");
        KTEST_ASSERT_NE(t0->kernel_stack_top, t1->kernel_stack_top, "kstack compartilhada!");
    END

    TEST("get_task out-of-range retorna NULL")
        KTEST_ASSERT_EQ((unsigned int)sched_get_task(-1), 0, "negativo retornou ptr");
        KTEST_ASSERT_EQ((unsigned int)sched_get_task(99), 0, "alto retornou ptr");
    END

    TEST("request_yield seta yield_pending")
        yield_pending = 0;
        sched_request_yield();
        KTEST_ASSERT_EQ(yield_pending, 1, "yield_pending nao foi setado");
        yield_pending = 0;  /* restaura — sched_start checa isso */
    END

    TEST("sleep transiciona task atual para SLEEPING")
        task_t *t = sched_get_task(0);
        task_state_t prev = t->state;
        sched_sleep(7);
        KTEST_ASSERT_EQ(t->state, TASK_SLEEPING, "estado != SLEEPING");
        KTEST_ASSERT_EQ(t->sleep_ticks, 7, "sleep_ticks errado");
        KTEST_ASSERT_EQ(yield_pending, 1, "sleep deveria pedir yield");
        /* Restaura — não queremos task SLEEPING vagando depois dos testes. */
        t->state = prev;
        t->sleep_ticks = 0;
        yield_pending = 0;
    END
}

/* ═══════════════════════════════════════════════════════════════════
 * SUÍTE 5 — Syscall dispatch (sem int 0x80 — chama o C direto)
 *
 * Testamos a numeração e o roteamento de cada syscall.  Não vai por
 * int 0x80 porque estamos em ring0 — bypassa a IDT e chama o handler
 * como função normal.  Cobre o mesmo código que rodaria em ring3.
 * ═══════════════════════════════════════════════════════════════════ */

static void suite_syscall(void) {
    ktest_log("\n[SUITE] Syscall dispatch\n");

    /* Estado limpo: ramdisk vazio, scheduler com pelo menos 1 task
     * (sys_sleep escreveria em tasks[current]; precisa existir). */
    vfs_init();
    if (sched_task_count() == 0) sched_add_task(0x1000);

    TEST("syscall desconhecida retorna -1")
        KTEST_ASSERT_EQ(syscall_dispatch(99, 0, 0, 0), (unsigned int)-1,
                        "unknown deveria retornar -1");
    END

    TEST("sys_create(7) + sys_open(6) — mesmo arquivo, mesmo fd")
        int fd_c = syscall_dispatch(7, (unsigned int)"sysc1", 0, 0);
        KTEST_ASSERT(fd_c >= 0, "sys_create retornou negativo");
        int fd_o = syscall_dispatch(6, (unsigned int)"sysc1", 0, 0);
        KTEST_ASSERT_EQ(fd_o, fd_c, "open devolveu fd diferente do create");
    END

    TEST("sys_fwrite(8) + sys_fread(9) — round-trip")
        int fd = syscall_dispatch(7, (unsigned int)"sysc2", 0, 0);
        int n  = syscall_dispatch(8, (unsigned int)fd, (unsigned int)"hi!", 0);
        KTEST_ASSERT_EQ(n, 3, "fwrite retornou bytes errados");

        char buf[16];
        int r = syscall_dispatch(9, (unsigned int)fd, (unsigned int)buf, 0);
        KTEST_ASSERT_EQ(r, 3, "fread retornou bytes errados");
        KTEST_ASSERT(buf[0]=='h' && buf[1]=='i' && buf[2]=='!', "dados corrompidos");
    END

    TEST("sys_yield(4) seta yield_pending")
        yield_pending = 0;
        int r = syscall_dispatch(4, 0, 0, 0);
        KTEST_ASSERT_EQ(r, 0, "sys_yield deveria retornar 0");
        KTEST_ASSERT_EQ(yield_pending, 1, "yield_pending nao mudou");
        yield_pending = 0;
    END

    TEST("sys_sleep(5) marca task atual como SLEEPING")
        task_t *t = sched_get_task(0);
        task_state_t prev = t->state;
        int r = syscall_dispatch(5, 12, 0, 0);
        KTEST_ASSERT_EQ(r, 0, "sys_sleep deveria retornar 0");
        KTEST_ASSERT_EQ(t->state, TASK_SLEEPING, "task nao foi pra SLEEPING");
        KTEST_ASSERT_EQ(t->sleep_ticks, 12, "sleep_ticks errado");
        t->state = prev;
        t->sleep_ticks = 0;
        yield_pending = 0;
    END
}

/* ═══════════════════════════════════════════════════════════════════
 * ktest_run — entrypoint chamado por kernel_main em modo KTEST.
 * ═══════════════════════════════════════════════════════════════════ */

void ktest_run(void) {
    serial_init();
    ktest_log("\n=== NoroshiOS kernel test suite ===\n");

    suite_pmm();
    suite_paging();
    suite_vfs();
    suite_sched();
    suite_syscall();

    ktest_log("\n=== Summary ===\n");
    ktest_log("  total:  ");  ktest_log_dec(ktest_total);  ktest_log("\n");
    ktest_log("  failed: ");  ktest_log_dec(ktest_failed); ktest_log("\n");

    if (ktest_failed == 0) {
        ktest_log("  RESULT: ALL TESTS PASSED\n");
        qemu_exit(QEMU_EXIT_OK);
    } else {
        ktest_log("  RESULT: FAILURES\n");
        qemu_exit(QEMU_EXIT_FAIL);
    }

    /* Defensivo: se isa-debug-exit não estiver configurado, trava aqui
     * em vez de cair em código indefinido. */
    for (;;) __asm__ volatile ("hlt");
}
