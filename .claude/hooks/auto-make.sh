#!/usr/bin/env bash
# auto-make.sh — PostToolUse hook para NoroshiOS
# Roda `make` automaticamente após Write ou Edit em arquivos fonte do kernel.
# Ativa no projeto ~/.claude/settings.json (veja .claude/settings.json).

set -euo pipefail

input="$(cat)"

if ! command -v jq >/dev/null 2>&1; then
  exit 0
fi

tool_name="$(echo "$input" | jq -r '.tool_name // empty')"
cwd="$(echo "$input" | jq -r '.cwd // empty')"

# Só age em Write ou Edit
if [[ "$tool_name" != "Write" && "$tool_name" != "Edit" ]]; then
  exit 0
fi

# Só age dentro do projeto noroshi-osdev
if [[ "$cwd" != *"noroshi-osdev"* ]]; then
  exit 0
fi

# Identifica o arquivo modificado
file_path="$(echo "$input" | jq -r '.tool_input.file_path // empty')"

# Só age em arquivos fonte do kernel
case "$file_path" in
  *.c|*.asm|*.ld|Makefile)
    ;;
  *)
    exit 0
    ;;
esac

echo "--- [auto-make] Arquivo modificado: $(basename "$file_path") — compilando..." >&2

PROJECT_DIR="$(dirname "$file_path")"
# Sobe até encontrar o Makefile
while [[ "$PROJECT_DIR" != "/" && ! -f "$PROJECT_DIR/Makefile" ]]; do
  PROJECT_DIR="$(dirname "$PROJECT_DIR")"
done

if [[ ! -f "$PROJECT_DIR/Makefile" ]]; then
  echo "[auto-make] Makefile não encontrado — pulando." >&2
  exit 0
fi

if make -C "$PROJECT_DIR" 2>&1; then
  echo "[auto-make] ✅ Build OK"
else
  echo "[auto-make] ❌ Build FALHOU — verifique os erros acima"
  exit 1
fi
