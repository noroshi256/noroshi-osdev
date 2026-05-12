#pragma once

/* qemu.h — Hooks para automação de testes no QEMU.
 *
 * O QEMU expõe um device sintético chamado isa-debug-exit:
 *   -device isa-debug-exit,iobase=0xf4,iosize=0x04
 *
 * Escrever qualquer byte na porta 0xf4 faz o QEMU encerrar imediatamente
 * com exit code = (byte << 1) | 1.  Convenções que usamos:
 *
 *   qemu_exit(0x10)  → QEMU sai com 33  → todos os testes passaram
 *   qemu_exit(0x11)  → QEMU sai com 35  → algum teste falhou
 *
 * O bit baixo sempre liga (| 1), então não dá pra sair com 0 — por isso
 * o Makefile compara contra 33, não 0.
 */

#include "io.h"

#define QEMU_EXIT_PORT  0xf4
#define QEMU_EXIT_OK    0x10   /* exit code real: 33 */
#define QEMU_EXIT_FAIL  0x11   /* exit code real: 35 */

static inline void qemu_exit(unsigned char code) {
    outb(QEMU_EXIT_PORT, code);
}
