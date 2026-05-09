---
description: Salva o progresso atual com commit git documentado
argument-hint: "[mensagem] — descrição opcional do que foi feito"
allowed-tools: Bash
---

# /checkpoint — Salvar progresso

Você foi invocado pelo comando `/checkpoint`. Argumento: **$ARGUMENTS**

## Ação

1. Verifique o que mudou:

```bash
cd ~/Projetos/noroshi-osdev && git status && git diff --stat
```

2. Se não há mudanças, informe o usuário e pare.

3. Se há mudanças, monte uma mensagem de commit:
   - Se `$ARGUMENTS` foi fornecido, use como base
   - Se não, descreva o que mudou pelos arquivos modificados
   - Prefixo: `feat:` (nova funcionalidade), `fix:` (correção), `wip:` (trabalho em andamento)

4. Faça o commit dos arquivos fonte (`.c`, `.asm`, `.ld`, `Makefile`, `.claude/`):

```bash
cd ~/Projetos/noroshi-osdev
git add <arquivos modificados>
git commit -m "<mensagem>"
git push
```

5. Confirme com: hash do commit, arquivos incluídos, link do repo.

## Regras

- ❌ Nunca commite `.o`, `.bin`, `.img` — o `.gitignore` cobre, mas confira
- ❌ Não use `git add .` — adicione arquivos explicitamente
- ✅ Se houver mudança no `.claude/`, inclua no commit
