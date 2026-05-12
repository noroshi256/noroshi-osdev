#pragma once

void         paging_init(void);
unsigned int paging_pd_addr(void);
unsigned int paging_get_cr3(void);

/* Aloca um novo Page Directory para um processo.
 * Copia as 4 PDEs do kernel (identity map 16MB) e zera o resto.
 * Retorna o endereço físico do novo PD (valor a escrever em CR3). */
unsigned int paging_create_user_pd(void);

/* Flags reutilizáveis nas chamadas de paging_map_user_page.
 * Idênticas às internas do paging.c — expostas pra o sched.c e testes. */
#define PG_PRESENT  (1u << 0)
#define PG_WRITE    (1u << 1)
#define PG_USER     (1u << 2)

/* Mapeia uma página de 4KB num PD arbitrário.
 *
 *   pd     : endereço físico do Page Directory alvo (de paging_create_user_pd)
 *   virt   : endereço virtual alinhado a 4KB onde a página vai aparecer
 *   phys   : página física (do pmm_alloc_page) que será apontada
 *   flags  : combinação de PG_PRESENT | PG_WRITE | PG_USER (PRESENT é forçado)
 *
 * Se o PDE correspondente ainda não tiver Page Table, aloca uma do PMM
 * e a registra no PD com USER|WRITE|PRESENT (a CPU exige U/S=1 nos DOIS
 * níveis pra permitir acesso de ring3).
 */
void paging_map_user_page(unsigned int pd, unsigned int virt,
                          unsigned int phys, unsigned int flags);
