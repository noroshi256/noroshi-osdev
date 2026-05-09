---
description: Compila e executa o NoroshiOS no QEMU
argument-hint: "[debug] — passa 'debug' para ativar -d int,cpu_reset e -no-reboot"
allowed-tools: Bash
---

# /run-qemu — Executar NoroshiOS no QEMU

Você foi invocado pelo comando `/run-qemu`. Argumento: **$ARGUMENTS**

## Ação

1. Compile primeiro:

```bash
cd ~/Projetos/noroshi-osdev && make 2>&1
```

   Se falhar, pare e reporte o erro (não tente rodar).

2. Execute o QEMU conforme o argumento:

**Modo normal** (sem argumento):
```bash
qemu-system-i386 -drive format=raw,file=os.img
```

**Modo debug** (`$ARGUMENTS` == "debug"):
```bash
qemu-system-i386 -drive format=raw,file=os.img -d int,cpu_reset -no-reboot 2>&1 | head -100
```

O modo debug loga interrupções e para no triple fault em vez de reiniciar.
Útil para diagnosticar crashes.

3. Informe o usuário que o QEMU foi iniciado (ele roda em janela separada no
   modo normal). No modo debug, mostre os primeiros logs de interrupção.

## Notas

- O QEMU abre uma janela gráfica separada — o usuário precisa olhar ela
- Para fechar o QEMU: fecha a janela ou `Ctrl+C` no terminal
- Se quiser usar GDB remoto, use a skill `osdev-debug` (ela tem o workflow
  com `-s -S`)
