---
description: Compila o NoroshiOS e mostra erros de forma organizada
argument-hint: "[clean] — passa 'clean' para limpar antes de compilar"
allowed-tools: Bash
---

# /build — Compilar NoroshiOS

Você foi invocado pelo comando `/build`. Argumento: **$ARGUMENTS**

## Ação

1. Se `$ARGUMENTS` contém `clean`, rode `make clean && make`. Caso contrário,
   só `make`.

2. Execute na raiz do projeto:

```bash
cd ~/Projetos/noroshi-osdev && make 2>&1
```

3. **Se o build falhar**, analise o erro:
   - Erro de compilação GCC: aponte o arquivo e linha, explique o que causou
   - Erro de link (undefined reference): diga qual símbolo falta e em qual objeto
   - Erro de NASM: indique qual instrução/diretiva está errada

4. **Se o build passar**, confirme:
   - Tamanho do `os.img` gerado
   - Se houve warnings de GCC (mesmo que não bloqueiem)

## Formato de saída

```
✅ Build OK — os.img: <tamanho>
[Warnings, se houver]
```

ou

```
❌ Build falhou

Arquivo: <arquivo:linha>
Erro: <mensagem>
Causa: <explicação>
Fix sugerido: <o que mudar>
```
