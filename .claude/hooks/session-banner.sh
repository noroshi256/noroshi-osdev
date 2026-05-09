#!/usr/bin/env bash
# session-banner.sh — SessionStart hook NoroshiOS
# Injeta contexto do projeto no início de cada sessão Claude.

set -euo pipefail

PROJECT="$HOME/Projetos/noroshi-osdev"

echo "=== NoroshiOS — Sessão iniciada ==="
echo ""

# Último commit
if git -C "$PROJECT" rev-parse HEAD >/dev/null 2>&1; then
  echo "Último commit:"
  git -C "$PROJECT" log -1 --format="  %h %s (%cr)" 2>/dev/null
  echo ""
fi

# Estado do build
if [[ -f "$PROJECT/os.img" ]]; then
  size=$(du -h "$PROJECT/os.img" | cut -f1)
  stale=$(find "$PROJECT" \( -name "*.c" -o -name "*.asm" -o -name "*.ld" \) -newer "$PROJECT/os.img" 2>/dev/null | wc -l)
  if [[ "$stale" -gt 0 ]]; then
    echo "Build: os.img ($size) — possivelmente desatualizado ($stale fonte(s) modificada(s))"
  else
    echo "Build: os.img ($size) — OK"
  fi
else
  echo "Build: os.img não existe — rode /build"
fi
echo ""

# Etapa atual
echo "Etapa atual: 7 — Ring 3 / modo usuário (ring3.asm em andamento)"
echo "Próxima:     8 — Shell mínimo + syscalls"
echo ""

# Arquivos modificados desde o último commit
changed=$(git -C "$PROJECT" status --short 2>/dev/null | grep -v '^\s*$' || true)
if [[ -n "$changed" ]]; then
  echo "Arquivos com mudanças locais:"
  git -C "$PROJECT" status --short 2>/dev/null | sed 's/^/  /'
fi

echo "==================================="
