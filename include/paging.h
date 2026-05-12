#pragma once

void         paging_init(void);
unsigned int paging_pd_addr(void);
unsigned int paging_get_cr3(void);

/* Aloca um novo Page Directory para um processo.
 * Copia as 4 PDEs do kernel (identity map 16MB) e zera o resto.
 * Retorna o endereço físico do novo PD (valor a escrever em CR3). */
unsigned int paging_create_user_pd(void);
