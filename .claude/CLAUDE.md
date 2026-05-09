# CLAUDE.md — NoroshiOS

OS bare-metal x86 escrito do zero em Assembly (NASM) + C (gcc -m32), rodando no
QEMU. Projeto de aprendizado de OSDev — sem libc, sem framework, tudo
implementado à mão.

---

## Idioma e tom

Português do Brasil. Termos técnicos em inglês quando necessário. **Modo
professor ativo**: explica o porquê de cada decisão de hardware/OS antes de
implementar.

## Stack

| Componente | Ferramenta |
|------------|-----------|
| Assembly   | NASM (x86 16/32-bit) |
| Kernel     | C (gcc -m32 -ffreestanding) |
| Emulador   | QEMU (qemu-system-i386) |
| Build      | Make + linker script customizado |

## Estrutura de arquivos

```
noroshi-osdev/
├── boot.asm      — bootloader 16-bit: GDT + protected mode + lê kernel do disco
├── entry.asm     — ponto de entrada do kernel (.text.entry via linker.ld)
├── isr.asm       — stubs de ISR (PUSHA/POPA + IRET)
├── ring3.asm     — trampolim para modo usuário (ring 3)
├── gdt.c         — GDT em C (descriptors, lgdt)
├── idt.c         — IDT em C + handlers de interrupção
├── kernel.c      — kernel principal: VGA, PMM init, IDT init, kernel_main
├── pmm.c         — Physical Memory Manager (bitmap allocator)
├── paging.c      — paginação x86 (page directory, page tables, cr3)
├── linker.ld     — controla ordem dos objetos (.text.entry antes de tudo)
└── Makefile      — build completo → os.img
```

## Mapa de memória

```
0x0000–0x03FF   IVT (Interrupt Vector Table) — BIOS
0x7C00          bootloader (carregado pelo BIOS)
0x1000          kernel carregado pelo bootloader (int 0x13)
0x90000         stack pointer inicial do kernel
0xB8000         framebuffer VGA texto (80×25, 2 bytes/célula)
```

## Flags de compilação obrigatórias

```makefile
-m32              # 32-bit
-ffreestanding    # sem libc, sem startup files
-fno-stack-protector
-fno-pic -fno-pie # sem GOT — obrigatório em bare-metal
-nostdlib
-O2
```

> **Por que `-fno-pic -fno-pie`?** GCC gera código PIC por padrão, que referencia
> `_GLOBAL_OFFSET_TABLE_`. Isso quebra no bare-metal porque não existe loader ELF.

## Build e execução

```bash
make          # compila tudo → os.img
make run      # roda no QEMU
make clean    # limpa artefatos
```

## Estado do projeto

| Etapa | Status | Arquivos |
|-------|--------|----------|
| 1 — Bootloader bare-metal (Hello World BIOS) | ✅ | boot.asm |
| 2 — Modo protegido (32-bit, GDT, framebuffer VGA) | ✅ | boot.asm, gdt.c |
| 3 — Kernel em C (VGA colorido, kernel_main) | ✅ | kernel.c, entry.asm, linker.ld |
| 4 — IDT + interrupções (timer PIT, teclado PS/2) | ✅ | idt.c, isr.asm |
| 5 — PMM (Physical Memory Manager, bitmap) | ✅ | pmm.c |
| 6 — Paginação x86 (page directory/tables, cr3) | ✅ | paging.c |
| 7 — Ring 3 / modo usuário (trampolim ASM) | 🔧 | ring3.asm |
| 8 — Shell mínimo + syscalls | ⬜ | — |

## Convenções de código do kernel

- **Sem libc**: não use `printf`, `malloc`, `string.h` — reimplemente o que precisar
- **`volatile`** em todo acesso a hardware (VGA, portas I/O)
- **`static`** em funções internas — sem linkagem externa desnecessária
- Alinhamento: estruturas GDT/IDT devem ser `__attribute__((packed))`
- Portas I/O: use `inb()`/`outb()` inline — nunca acesso direto de memória

## Comandos disponíveis neste projeto

| Comando | O que faz |
|---------|-----------|
| `/build` | Compila o projeto e mostra erros |
| `/run-qemu` | Compila e executa no QEMU |

## Antes de propor qualquer mudança

1. Leia o arquivo fonte completo (não suponha o estado)
2. Verifique se o Makefile já tem a regra necessária
3. Verifique o linker.ld se adicionar novo arquivo `.c` ou `.asm`
4. Teste com `make` antes de declarar que funciona

## Erros comuns neste projeto

| Sintoma | Causa provável |
|---------|----------------|
| Triple fault imediato | Stack não inicializada, GPF não tratada |
| `_GLOBAL_OFFSET_TABLE_` no link | Faltou `-fno-pic -fno-pie` |
| Kernel não executa (tela preta) | Ordem errada no link — `entry.o` deve ser primeiro |
| Interrupção loop infinito | IDT sem EOI (`outb(0x20, 0x20)`) no handler |
