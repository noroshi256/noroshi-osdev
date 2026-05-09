#!/usr/bin/env bash
# block-dangerous-rm.sh — PreToolUse hook NoroshiOS
# Bloqueia rm destrutivo e remoção avulsa de artefatos do kernel.

set -euo pipefail

input="$(cat)"

if command -v jq >/dev/null 2>&1; then
  cmd="$(echo "$input" | jq -r '.tool_input.command // empty')"
else
  cmd="$(echo "$input" | grep -oP '"command"\s*:\s*"\K[^"]+' || echo "")"
fi

# Padrões globalmente perigosos
dangerous_patterns=(
  '\brm\s+(-[a-zA-Z]*[rRfF][a-zA-Z]*\s+)+/\s*$'
  '\brm\s+(-[a-zA-Z]*[rRfF][a-zA-Z]*\s+)+~\s*$'
  '\brm\s+(-[a-zA-Z]*[rRfF][a-zA-Z]*\s+)+\$HOME\s*$'
  '\bdd\s+if=/dev/(zero|random|urandom)\s+of=/dev/[sh]d'
  ':\(\)\s*\{\s*:\|:&\s*\}\s*;\s*:'
  '\bmkfs\.\w+\s+/dev/[sh]d'
)

for pattern in "${dangerous_patterns[@]}"; do
  if echo "$cmd" | grep -qE "$pattern"; then
    echo "🛑 [noroshi-osdev] Comando bloqueado: padrão destrutivo detectado." >&2
    echo "   Comando: $cmd" >&2
    echo "   Execute manualmente fora do Claude Code se tiver certeza." >&2
    exit 2
  fi
done

# Padrões específicos do projeto: rm avulso em artefatos do kernel
# (o jeito certo é `make clean`, não rm manual)
kernel_artifacts='\brm\b.*(boot\.bin|kernel\.bin|kernel\.o|entry\.o|isr\.o|idt\.o|pmm\.o|paging\.o|os\.img)'
if echo "$cmd" | grep -qE "$kernel_artifacts"; then
  # Permite se vier de `make clean` (tem "make" na mesma linha)
  if echo "$cmd" | grep -q 'make'; then
    exit 0
  fi
  echo "🛑 [noroshi-osdev] Remoção de artefato de build bloqueada." >&2
  echo "   Comando: $cmd" >&2
  echo "   Use 'make clean' em vez de rm direto." >&2
  exit 2
fi

exit 0
