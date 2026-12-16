#!/bin/bash
# Installs Gato de Mesa on a Mac from the latest GitHub release.
#   curl -fsSL https://devrafaelsoares.github.io/gato-de-mesa/instalar/mac.sh | bash
# A file a browser downloads is marked for Gatekeeper, which refuses an app that Apple has not
# notarized ("A Apple não pôde verificar..."). curl does not mark what it downloads, so the app
# opens straight away. Nothing here needs sudo.
set -euo pipefail

REPO="devrafaelsoares/gato-de-mesa"
APP="Gato de Mesa.app"

say() { printf '\033[1;33m🐱 %s\033[0m\n' "$*"; }
fail() { printf '\033[1;31m%s\033[0m\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || fail "Este instalador é para Mac. No Windows e no Linux, baixe pela página."

case "$(uname -m)" in
  arm64) ARCH=arm64 ;;
  x86_64)
    # a Terminal running under Rosetta says x86_64 on an Apple Silicon Mac
    if [ "$(sysctl -in hw.optional.arm64 2>/dev/null)" = "1" ]; then ARCH=arm64; else ARCH=x64; fi ;;
  *) fail "Não reconheci o processador deste Mac ($(uname -m))." ;;
esac

# /Applications when this user can write there (admins can), otherwise ~/Applications
DEST="/Applications"
[ -w "$DEST" ] || { DEST="$HOME/Applications"; mkdir -p "$DEST"; }

TMP="$(mktemp -d)"
MOUNT="$TMP/volume"
cleanup() {
  hdiutil detach "$MOUNT" -quiet >/dev/null 2>&1 || true
  rm -rf "$TMP"
}
trap cleanup EXIT

say "Baixando o Gato de Mesa para $([ "$ARCH" = arm64 ] && echo "Apple Silicon" || echo "Intel")..."
curl -fL --progress-bar -o "$TMP/gato.dmg" \
  "https://github.com/$REPO/releases/latest/download/GatoDeMesa-macOS-$ARCH.dmg" \
  || fail "Não consegui baixar. Confira a internet e tente de novo."

say "Instalando em $DEST..."
mkdir -p "$MOUNT"
hdiutil attach "$TMP/gato.dmg" -nobrowse -readonly -quiet -mountpoint "$MOUNT"
# quit a running copy before replacing it
pkill -x "Gato de Mesa" >/dev/null 2>&1 || true
rm -rf "$DEST/$APP"
ditto "$MOUNT/$APP" "$DEST/$APP"
xattr -dr com.apple.quarantine "$DEST/$APP" 2>/dev/null || true
# sign it again here, ad hoc and without the hardened runtime: older builds came with it on, and
# its library validation then refuses Electron Framework ("different Team IDs") and nothing opens
codesign --force --deep --sign - "$DEST/$APP" >/dev/null 2>&1 || true

say "Pronto! Abrindo o gato."
open "$DEST/$APP"
cat <<'EOF'

Para ele acompanhar o que você digita, abra Ajustes do Sistema > Privacidade e Segurança
e ligue o Gato de Mesa em Monitoramento de Entrada e em Acessibilidade.
EOF
