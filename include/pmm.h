#pragma once

void  pmm_init(void);
void* pmm_alloc_page(void);
void  pmm_free_page(void* addr);
int   pmm_free_count(void);
