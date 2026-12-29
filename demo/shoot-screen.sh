#!/usr/bin/env bash
# ui/mock.html の初期状態を docs/images/screen.png(1200x720)に撮る。WSL 用。
# headless の Chromium が要る。場所は CHROME で変えられる。
set -euo pipefail
cd "$(dirname "$0")/.."
chrome=${CHROME:-$(ls -d "$HOME"/.cache/ms-playwright/chromium_headless_shell-*/*/chrome-headless-shell | tail -1)}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cat > "$work/fonts.conf" <<X
<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><dir>/mnt/c/Windows/Fonts</dir><cachedir>${XDG_CACHE_HOME:-$HOME/.cache}/rpb-fontconfig</cachedir></fontconfig>
X
# 余白を消し、画面だけを撮る
sed 's/padding: 32px 16px;/padding: 0;/' ui/mock.html > "$work/mock.html"
mkdir -p docs/images
FONTCONFIG_FILE="$work/fonts.conf" "$chrome" --no-sandbox --user-data-dir="$work/profile" --hide-scrollbars \
  --force-device-scale-factor=2 --window-size=600,360 --virtual-time-budget=2000 \
  --screenshot="$PWD/docs/images/screen.png" "file://$work/mock.html" 2>/dev/null
