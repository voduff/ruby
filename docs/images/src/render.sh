#!/usr/bin/env bash
# Renders the pictures of the README from their sources. Needs Chrome or Chromium: CHROME=/path/to/chrome ./render.sh
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
CHROME="${CHROME:-$(command -v google-chrome || command -v chromium)}"
shot() { # SOURCE OUTPUT WIDTH HEIGHT [SCALE]
  local profile; profile="$(mktemp -d)"
  "$CHROME" --headless --disable-gpu --hide-scrollbars --user-data-dir="$profile" --default-background-color=00000000 \
    --force-device-scale-factor="${5:-2}" --window-size="$3,$4" --screenshot="$(readlink -m "$2")" "file://$PWD/$1" >/dev/null 2>&1
  rm -rf "${profile:?}"
}
shot logo.svg ../../../logo.png 512 512 1
for theme in light dark; do
  [ -f benchmark.html ] && shot "benchmark.html?$theme" "../benchmark-$theme.png" 880 430
  [ -f frame.html ] && shot "frame.html?$theme" "../frame-$theme.png" 880 400
done
