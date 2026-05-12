/* sched.c — Scheduler round-robin simples (etapa 10)
 *
 * Não há preempção via lock — single-core, interrupções desabilitadas
 * no handler do timer (interrupt gate desliga IF), então sched_tick
 * nunca é reentrado.
 */

#include "sched.h"
#include "pmm.h"
#include "gdt.h"
#include "paging.h"

/* Seletores ring3 com RPL=3 (bits 0-1 = 11) */
#define RING3_CODE 0x1B   /* GDT[3] << 3 | 3 */
#define RING3_DATA 0x23   /* GDT[4] << 3 | 3 */

#define KSTACK_SIZE 4096  /* 1 página por task — suficiente para frames de interrupção */

static task_t tasks[MAX_TASKS];
static int task_count = 0;
static int current    = 0;

/* Flag lida pelo isr_syscall_stub após syscall_dispatch retornar.
 * Se 1, o stub faz context switch idêntico ao do timer (push esp →
 * call sched_tick → mov esp, eax) antes de popa+iret. */
int yield_pending = 0;

void sched_request_yield(void) {
    yield_pending = 1;
}

void sched_init(void) {
    task_count = 0;
    current    = 0;
}

/* Accessors usados pelos testes (e disponíveis pro debug futuro).
 * Reading-only — testes só observam, não mexem nos índices. */
int sched_task_count(void) {
    return task_count;
}

task_t *sched_get_task(int i) {
    if (i < 0 || i >= task_count) return 0;
    return &tasks[i];
}

/* sched_add_task — cria uma nova task ring3.
 *
 * Aloca uma kernel stack do PMM e monta um frame falso como se a task
 * tivesse sido interrompida enquanto rodava em ring3. Quando o scheduler
 * "restaurar" esse frame via popa+iret, a CPU vai saltar para entry_ring3
 * com ESP=user_stack_top e CPL=3.
 *
 * Layout que montamos na kernel stack (endereços crescem para cima):
 *
 *   [kernel_esp + 0 ]  EDI = 0          ← popa começa aqui
 *   [kernel_esp + 4 ]  ESI = 0
 *   [kernel_esp + 8 ]  EBP = 0
 *   [kernel_esp + 12]  ESP_junk = 0      (popa pula este)
 *   [kernel_esp + 16]  EBX = 0
 *   [kernel_esp + 20]  EDX = 0
 *   [kernel_esp + 24]  ECX = 0
 *   [kernel_esp + 28]  EAX = 0
 *   [kernel_esp + 32]  EIP = entry_ring3 ← iret começa aqui
 *   [kernel_esp + 36]  CS  = 0x1B (ring3)
 *   [kernel_esp + 40]  EFLAGS = 0x202   (IF=1, bit1=1)
 *   [kernel_esp + 44]  ESP3 = user_stack_top (cross-privilege: iret restaura ESP)
 *   [kernel_esp + 48]  SS3  = 0x23 (ring3 data segment)
 */
void sched_add_task(unsigned int entry) {
    task_t *t = &tasks[task_count];
    t->id    = task_count++;
    t->state = TASK_READY;

    unsigned char *kstack = (unsigned char *)pmm_alloc_page();
    t->kernel_stack_top   = (unsigned int)(kstack + KSTACK_SIZE);

    /* Cada processo ganha seu próprio Page Directory.
     * O kernel mapping (16MB) é copiado automaticamente por
     * paging_create_user_pd — o processo enxerga o kernel,
     * mas user pages são privadas. */
    t->page_dir = paging_create_user_pd();

    /* User stack privado: aloca 1 página física e mapeia em
     * USER_STACK_TOP-4096 dentro do PD desta task. Outras tasks
     * têm o mesmo virt apontando pra páginas físicas diferentes —
     * isolamento de memória entre processos. */
    unsigned int ustack_phys = (unsigned int)pmm_alloc_page();
    paging_map_user_page(t->page_dir,
                         USER_STACK_TOP - 4096, ustack_phys,
                         PG_WRITE | PG_USER);

    /* Constrói o frame de baixo para cima (sp decrementa a cada *--sp) */
    unsigned int *sp = (unsigned int *)(kstack + KSTACK_SIZE);

    /* Frame do iret — CPU consome na transição ring0→ring3 */
    *--sp = RING3_DATA;        /* SS3   */
    *--sp = USER_STACK_TOP;    /* ESP3 — topo do stack PRIVADO em ring3 */
    *--sp = 0x202;       /* EFLAGS: IF=1, bit1 reservado (sempre 1 em x86) */
    *--sp = RING3_CODE;  /* CS3   */
    *--sp = entry;       /* EIP   */

    /* Frame do pusha — PUSHA empilha: EAX ECX EDX EBX ESP EBP ESI EDI
     * Construímos ao contrário (EAX primeiro, EDI por último),
     * pois sp decrementa: o primeiro *--sp vai para o endereço mais alto. */
    *--sp = 0; /* EAX */
    *--sp = 0; /* ECX */
    *--sp = 0; /* EDX */
    *--sp = 0; /* EBX */
    *--sp = 0; /* ESP (popa incrementa sp sem salvar — valor aqui é irrelevante) */
    *--sp = 0; /* EBP */
    *--sp = 0; /* ESI */
    *--sp = 0; /* EDI */

    t->kernel_esp = (unsigned int)sp;
}

/* sched_tick — chamado pelo isr_timer_stub a cada tick do timer.
 *
 * Recebe o ESP atual (topo do frame PUSHA da task atual),
 * salva, escolhe a próxima task (round-robin), atualiza TSS.esp0
 * e retorna o kernel_esp da próxima task.
 *
 * O stub faz: mov esp, eax (retorno) → popa → iret.
 */
unsigned int sched_tick(unsigned int esp) {
    tasks[current].kernel_esp = esp;

    /* Acorda tasks que terminaram de dormir */
    for (int i = 0; i < task_count; i++) {
        if (tasks[i].state == TASK_SLEEPING) {
            if (--tasks[i].sleep_ticks == 0)
                tasks[i].state = TASK_READY;
        }
    }

    /* Round-robin pulando SLEEPING e DEAD.
     * Se nenhuma task estiver READY (todas dormindo), mantém a atual —
     * o timer vai continuar decrementando até alguém acordar. */
    int next = current;
    for (int i = 1; i <= task_count; i++) {
        int c = (current + i) % task_count;
        if (tasks[c].state == TASK_READY || tasks[c].state == TASK_RUNNING) {
            next = c;
            break;
        }
    }
    current = next;

    /* Troca o espaço de endereçamento: carrega o PD da próxima task.
     *
     * Por que é seguro fazer aqui (dentro de sched_tick)?
     *   Ainda estamos na kernel stack, cujos endereços (> 0x100000) são
     *   mapeados identicamente em TODOS os PDs.  Após o mov CR3, o TLB
     *   é flusheado, mas a próxima instrução buscada ainda encontra o
     *   código do kernel mapeado corretamente.
     *
     * O isr_timer_stub vai então:  mov esp, eax → popa → iret
     *   Esse "eax" (kernel_esp abaixo) aponta para a kernel stack da
     *   nova task — também dentro dos 16MB compartilhados.  Seguro. */
    __asm__ volatile ("mov %0, %%cr3" : : "r"(tasks[current].page_dir) : "memory");

    tss_set_esp0(tasks[current].kernel_stack_top);
    return tasks[current].kernel_esp;
}

/* sched_sleep — coloca a task atual pra dormir N ticks e cede a CPU.
 *
 * O yield imediato garante que a task sai do caminho agora — sem ele,
 * ela continuaria rodando até o próximo tick do timer. */
void sched_sleep(unsigned int ticks) {
    tasks[current].state       = TASK_SLEEPING;
    tasks[current].sleep_ticks = ticks;
    sched_request_yield();
}

/* sched_start — inicia o scheduler lançando a task 0.
 *
 * Equivalente ao antigo jump_to_ring3, mas genérico:
 * restaura o frame falso que montamos em sched_add_task via popa+iret.
 * Nunca retorna.
 */
void sched_start(void) {
    tss_set_esp0(tasks[0].kernel_stack_top);

    /* Ativa o espaço de endereçamento da task 0 antes do primeiro iret.
     * A partir daqui, CR3 sempre reflete a task em execução. */
    __asm__ volatile ("mov %0, %%cr3" : : "r"(tasks[0].page_dir) : "memory");

    unsigned int esp = tasks[0].kernel_esp;
    __asm__ volatile (
        "mov %0, %%esp \n"
        "popa          \n"
        "iret          \n"
        : : "r"(esp)
    );
    __builtin_unreachable();
}
