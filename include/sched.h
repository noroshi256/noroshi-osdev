#pragma once

/* Máximo de tasks simultâneas */
#define MAX_TASKS 8

typedef enum { TASK_READY = 0, TASK_RUNNING, TASK_SLEEPING, TASK_DEAD } task_state_t;

/* Estado salvo de uma task durante um context switch.
 *
 * kernel_esp: topo do frame PUSHA+iret guardado na kernel stack da task.
 *   Quando restauramos, basta "mov esp, kernel_esp; popa; iret".
 *
 * kernel_stack_top: topo da página alocada para kernel stack.
 *   Usado para atualizar TSS.esp0 antes da task rodar em ring3.
 *   Sem isso, a próxima interrupção vindа de ring3 usaria a kernel stack
 *   errada e corromperia o contexto de outra task.
 */
typedef struct {
    unsigned int kernel_esp;
    unsigned int kernel_stack_top;
    unsigned int page_dir;        /* endereço físico do PD — valor gravado em CR3 */
    task_state_t state;
    int id;
    unsigned int sleep_ticks;     /* decrementado a cada IRQ0; 0 = acordada */
    unsigned int heap_end;        /* topo atual do heap user-space (cresce com sys_brk) */
} task_t;

/* Base do heap user-space — acima dos segmentos ELF (0x08048000) e abaixo da stack */
#define HEAP_BASE 0x10000000u

/* Endereço virtual do topo do user stack — definido fora da identity-map,
 * cada task vê o mesmo virt apontando pra páginas físicas privadas. */
#define USER_STACK_TOP  0xC0000000u

void         sched_init(void);

/* Cria uma nova task ring3. Aloca internamente:
 *   - Page Directory privado (paging_create_user_pd)
 *   - 1 página física pra user stack, mapeada em virt USER_STACK_TOP-4096
 * O caller só passa o entry point. */
void         sched_add_task(unsigned int entry_ring3);

/* Variante para o ELF loader: recebe um PD já construído (com segmentos
 * do programa mapeados). Ainda aloca user stack privado dentro desse PD. */
void         sched_add_task_with_pd(unsigned int entry, unsigned int pd);

/* Marca a task atual como TASK_DEAD e cede a CPU.
 * Usado por sys_exit para encerrar apenas a task corrente, não o sistema. */
void         sched_exit_current(void);

void         sched_start(void);               /* nunca retorna */
unsigned int sched_tick(unsigned int esp);    /* chamado do isr_timer_stub */
void         sched_request_yield(void);       /* sinaliza troca voluntária de CPU */
void         sched_sleep(unsigned int ticks); /* dorme N ticks e cede a CPU */

/* Accessors para testes — devolvem só leitura do estado interno. */
int      sched_task_count(void);
task_t  *sched_get_task(int i);      /* retorna 0 se i fora de range */
task_t  *sched_current_task(void);   /* retorna ponteiro para a task em execução */

/* Cria uma task cujo kernel stack já foi montado pelo chamador (fork).
 * Retorna o id da nova task, ou -1 se MAX_TASKS foi atingido. */
int sched_add_fork_task(unsigned int pd, unsigned int kernel_esp,
                        unsigned int kernel_stack_top, unsigned int heap_end);
