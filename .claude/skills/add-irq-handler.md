---
name: add-irq-handler
description: |
  Skill para adicionar um novo handler de interrupção (IRQ) no NoroshiOS.
  Ative quando o usuário pedir para "adicionar interrupção", "criar handler
  de teclado/timer/...", "registrar IRQ", "novo ISR", ou qualquer variação
  de implementar uma nova interrupção no kernel.
  O fluxo tem 4 passos fixos que sempre se repetem neste projeto:
  stub ASM → declaração C → registro na IDT → implementação + teste.
allowed-tools: Read, Edit, Bash
---

# add-irq-handler — Adicionar novo IRQ handler no NoroshiOS

Workflow para adicionar um handler de interrupção de forma correta e completa.
Sempre 4 passos — pular qualquer um garante triple fault ou loop infinito.

## Os 4 passos (nunca pule nenhum)

### Passo 1 — Stub ASM em `isr.asm`

Todo IRQ precisa de um stub assembly que salva contexto, chama o handler C e
restaura. Copie o padrão existente:

```nasm
global irqN_stub
irqN_stub:
    pusha
    call irqN_handler   ; handler C
    popa
    iret
```

Se o IRQ vem do PIC (IRQ 0–15), o vetor na IDT é `IRQ + 32` (ex: IRQ 1 → vetor 33).

### Passo 2 — Declaração em `idt.c`

Declare o stub como `extern` e implemente o handler:

```c
extern void irqN_stub(void);

void irqN_handler(void) {
    // sua lógica aqui

    outb(0x20, 0x20);  // EOI — OBRIGATÓRIO para IRQ 0-7
    // Para IRQ 8-15: outb(0xA0, 0x20); outb(0x20, 0x20);
}
```

### Passo 3 — Registrar na IDT

Dentro da função que inicializa a IDT, adicione:

```c
idt_set_gate(VETOR, (uint32_t)irqN_stub, 0x08, 0x8E);
// 0x08 = code segment selector
// 0x8E = Present + DPL=0 + 32-bit interrupt gate
```

### Passo 4 — Teste com QEMU

```bash
make && qemu-system-i386 -drive format=raw,file=os.img
```

Se travar: rode com `-d int,cpu_reset -no-reboot` para ver qual vetor está
causando o problema (skill `osdev-debug`).

## Checklist antes de marcar como feito

- [ ] Stub tem `pusha` / `popa` / `iret`?
- [ ] Handler C tem `outb(0x20, 0x20)` no final (EOI)?
- [ ] Gate registrado com vetor correto (IRQ N → vetor N+32)?
- [ ] `make` compila sem erros?
- [ ] Testado no QEMU sem triple fault?

## Tabela de vetores dos IRQs comuns

| IRQ | Vetor (IDT) | Dispositivo |
|-----|-------------|-------------|
| 0   | 32          | PIT Timer |
| 1   | 33          | Teclado PS/2 |
| 3   | 35          | COM2 (serial) |
| 4   | 36          | COM1 (serial) |
| 12  | 44          | Mouse PS/2 |
| 14  | 46          | ATA primária |

## Anti-padrões

- Não esqueça o EOI — interrupção vai lokar em loop silenciosamente
- Não declare o handler como `static` — precisa de linkagem externa pro stub ASM
- Não registre o mesmo vetor duas vezes — o segundo sobrescreve o primeiro sem aviso
