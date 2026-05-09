# CLAUDE.md — NoroshiOS

OS bare-metal x86, NASM + C (gcc -m32), sem libc, roda no QEMU.
Idioma: pt-BR. Modo professor ativo — explica o porquê antes de implementar.

## Arquivos

| Arquivo | Papel |
|---------|-------|
| `boot.asm` | Bootloader: GDT, protected mode, carrega kernel via int 0x13 |
| `entry.asm` | Ponto de entrada (.text.entry — linker.ld garante que vem primeiro) |
| `isr.asm` | Stubs de ISR: PUSHA/POPA/IRET |
| `ring3.asm` | Trampolim para ring 3 (modo usuário) |
| `gdt.c` | GDT em C |
| `idt.c` | IDT + handlers de interrupção |
| `kernel.c` | VGA, kernel_main, inicialização |
| `pmm.c` | Physical Memory Manager (bitmap allocator) |
| `paging.c` | Paginação x86 (page dir/tables, cr3) |
| `linker.ld` | Ordem dos objetos: .text.entry antes de tudo |

## Mapa de memória

```
0x7C00   bootloader    0x1000   kernel
0x90000  stack         0xB8000  VGA framebuffer (80×25)
```

## Build

```bash
make        # → os.img
make run    # QEMU
make clean  # limpa .o .bin .img
```

Flags obrigatórias: `-m32 -ffreestanding -fno-pic -fno-pie -nostdlib`

## Estado atual

- ✅ Etapas 1–6: bootloader, protected mode, GDT, IDT, VGA, PMM, paginação
- 🔧 Etapa 7: ring3.asm — modo usuário em andamento
- ⬜ Etapa 8: shell mínimo + syscalls

## Regras do kernel

- Sem libc — reimplemente o que precisar
- `volatile` em todo acesso a hardware
- `__attribute__((packed))` em structs GDT/IDT
- `static` em funções internas
- EOI obrigatório em todo IRQ handler: `outb(0x20, 0x20)`

## Antes de qualquer mudança

1. Leia o arquivo completo — não suponha
2. Se adicionar `.c` ou `.asm`: atualiza `Makefile` + `linker.ld`
3. Rode `make` antes de declarar que funciona

## Comandos

`/build` · `/run-qemu [debug]` · `/checkpoint`
