#!/bin/sh
# Instala o Gato de Mesa só para você, em ~/.local (sem sudo):
#   ./instalar.sh            instala (ou atualiza)
#   ./instalar.sh --remover  desinstala
set -eu

here=$(cd "$(dirname "$0")" && pwd)
prefix=${PREFIX:-"$HOME/.local"}
bin="$prefix/bin/gato-de-mesa"
share="$prefix/share/gato-de-mesa"
icon="$prefix/share/icons/hicolor/512x512/apps/gato-de-mesa.png"
desktop="$prefix/share/applications/gato-de-mesa.desktop"

if [ "${1:-}" = "--remover" ]; then
  pkill -x gato-de-mesa 2>/dev/null || true
  rm -rf "$bin" "$share" "$icon" "$desktop"
  echo "Gato de Mesa removido."
  exit 0
fi

# a cat already running is closed before its files are replaced
pkill -x gato-de-mesa 2>/dev/null || true

install -Dm755 "$here/gato-de-mesa" "$bin"
mkdir -p "$share"
rm -rf "$share/assets" "$share/extension"
cp -r "$here/assets" "$share/assets"
cp -r "$here/extension" "$share/extension"
install -Dm644 "$here/assets/icon.png" "$icon"
mkdir -p "$(dirname "$desktop")"
sed "s|@BIN@|$bin|" "$here/gato-de-mesa.desktop" > "$desktop"
update-desktop-database "$prefix/share/applications" 2>/dev/null || true
gtk-update-icon-cache -q "$prefix/share/icons/hicolor" 2>/dev/null || true

echo "Gato de Mesa instalado. Ele aparece no menu de aplicativos como \"Gato de Mesa\"."
if ! id -nG | tr ' ' '\n' | grep -qx input; then
  echo
  echo "Para o gato ver o teclado, seu usuário precisa estar no grupo input:"
  echo "  sudo usermod -aG input \$USER"
  echo "Depois saia da sessão e entre de novo."
fi
