---
description: Delega revisão de código do kernel para o agente kernel-reviewer
argument-hint: "[arquivo] — ex: idt.c, paging.c. Sem argumento revisa arquivos modificados."
allowed-tools: Bash, Agent
---

# /review — Code Review do Kernel

Você foi invocado pelo comando `/review`. Argumento: **$ARGUMENTS**

## Ação

### 1. Determine o alvo da revisão

- Se `$ARGUMENTS` tem nome de arquivo (ex: `idt.c`), revisa só esse arquivo
- Se `$ARGUMENTS` está vazio, identifique os arquivos modificados:

```bash
cd ~/Projetos/noroshi-osdev && git diff --name-only HEAD
```

  Se não houver nada modificado, revisa o arquivo da etapa atual: `ring3.asm`

### 2. Delegue ao agente kernel-reviewer

Spawne o subagent `kernel-reviewer` passando:
- O caminho completo do(s) arquivo(s) a revisar
- O contexto: "Kernel bare-metal x86, sem libc, gcc -m32 -ffreestanding"

### 3. Apresente o relatório

Exiba o resultado do agente na íntegra — não resuma nem filtre.
Se houver problemas críticos, destaque antes do relatório completo.

### 4. Pergunte se quer corrigir

Após o relatório: "Quer que eu corrija algum dos problemas encontrados?"
