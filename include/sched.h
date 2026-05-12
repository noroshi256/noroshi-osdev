#pragma once

/* Máximo de tasks simultâneas */
#define MAX_TASKS 4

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
} task_t;

void         sched_init(void);
void         sched_add_task(unsigned int entry_ring3, unsigned int user_stack_top);
void         sched_start(void);               /* nunca retorna */
unsigned int sched_tick(unsigned int esp);    /* chamado do isr_timer_stub */
void         sched_request_yield(void);       /* sinaliza troca voluntária de CPU */
void         sched_sleep(unsigned int ticks); /* dorme N ticks e cede a CPU */

/* Accessors para testes — devolvem só leitura do estado interno. */
int      sched_task_count(void);
task_t  *sched_get_task(int i);   /* retorna 0 se i fora de range */
