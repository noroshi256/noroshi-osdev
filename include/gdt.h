#pragma once

void gdt_init(void);
void tss_set_esp0(unsigned int esp0);
