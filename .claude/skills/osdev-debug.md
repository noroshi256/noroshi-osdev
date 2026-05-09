---
name: osdev-debug
description: |
  Skill para depurar o kernel NoroshiOS. Ative quando:
  - o QEMU travar, reiniciar ou fechar sozinho (triple fault)
  - uma interrupção entrar em loop infinito
  - o kernel não imprimir nada (tela preta)
  - houver erro de link (undefined symbol, wrong section)
  - `make` falhar com erro de compilação
  Ative também quando o usuário disser "travou", "triple fault", "não imprime",
  "erro de link", "GPF", "page fault", "debug", ou pedir pra usar GDB com QEMU.
allowed-tools: Read, Bash, Grep
---

# osdev-debug — Diagnóstico de Kernel NoroshiOS

Skill para investigar travamentos, triple faults, erros de compilação/link e
comportamentos inesperados no kernel NoroshiOS.

## Quando usar

- Triple fault (QEMU reinicia em loop ou fecha)
- Tela preta (kernel não executa ou trava antes de imprimir)
- General Protection Fault (#GP) ou Page Fault (#PF) inesperado
- Interrupção em loop infinito
- Erro de link (`undefined reference`, `wrong section`)
- Erro de compilação GCC

## Workflow de diagnóstico

### 1. Reproduza com QEMU verboso

```bash
cd ~/Projetos/noroshi-osdev
make clean && make
qemu-system-i386 -drive format=raw,file=os.img -d int,cpu_reset -no-reboot 2>&1 | head -80
```

- `-d int` loga todas as interrupções
- `-d cpu_reset` loga triple fault (CPU reset)
- `-no-reboot` para no triple fault em vez de reiniciar

### 2. GDB remoto (para travamentos silenciosos)

Terminal 1 — QEMU aguardando GDB:
```bash
qemu-system-i386 -drive format=raw,file=os.img -s -S -no-reboot
```

Terminal 2 — GDB conecta:
```bash
gdb
(gdb) target remote localhost:1234
(gdb) set architecture i386
(gdb) break *0x1000        # ponto de entrada do kernel
(gdb) continue
(gdb) x/20i $eip           # disassembly em torno do EIP atual
(gdb) info registers       # registradores
```

### 3. Diagnóstico por sintoma

| Sintoma | Causa provável | Onde olhar |
|---------|---------------|-----------|
| Reinicia em loop | Triple fault sem handler | idt.c — IDT incompleta? |
| Tela preta após boot | `entry.asm` não chama `kernel_main` | entry.asm, linker.ld |
| Tela preta, sem triple fault | `vga_clear` zerando área errada | kernel.c — VGA_ADDRESS |
| Loop em interrupção | EOI não enviado ao PIC | idt.c — falta `outb(0x20, 0x20)` |
| `_GLOBAL_OFFSET_TABLE_` | GCC gerou PIC | Makefile — falta `-fno-pic -fno-pie` |
| Kernel não carregado | Bootloader não lê disco corretamente | boot.asm — `int 0x13` |

### 4. Checar integridade do binário

```bash
# Tamanho do kernel (deve ser > 0 e caber no disco)
ls -la kernel.bin boot.bin os.img

# Ver os primeiros bytes do kernel (deve começar com código, não zeros)
xxd kernel.bin | head -5

# Verificar que entry.o é o primeiro objeto linkado
objdump -d -M intel kernel.bin | head -30
```

### 5. Erros de link comuns

```bash
# Ver todos os símbolos undefined
ld -m elf_i386 -T linker.ld --oformat binary entry.o isr.o kernel.o idt.o pmm.o paging.o -o kernel.bin 2>&1
```

## Formato de saída

```
Diagnóstico: <sintoma identificado>

Causa: <explicação técnica>

Fix:
<diff ou comando pra corrigir>

Verificação: <como confirmar que resolveu>
```

## Anti-padrões

- Não declare "funciona" sem rodar `make run`
- Não adicione `printf` — use `vga_print` do kernel.c
- Não ignore warnings de GCC — em bare-metal, warning de alinhamento pode ser crash
