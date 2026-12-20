#!/bin/sh
# Run the released al-khaser.exe (KVM checks only) under Wine in a fresh prefix.
# Used on the host by run_matrix.sh and inside each guest by the probe /init.
EXE="$(cd "$(dirname "$0")/.." && pwd)/build/al-khaser_x64.exe"
WINEPREFIX="$(mktemp -d)"
export WINEPREFIX WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml="
unset DISPLAY WAYLAND_DISPLAY
echo "=== ALKHASER BEGIN"
if command -v wine >/dev/null && [ -f "$EXE" ]; then
  echo "# $(wine --version)"
  wineboot --init >/dev/null 2>&1
  (cd "$WINEPREFIX" && wine "$EXE" --check KVM < /dev/null 2>&1 | cat); echo
  wineserver -k 2>/dev/null
else
  echo "# skipped: wine or $EXE not found"
fi
echo "=== ALKHASER END"
rm -rf "$WINEPREFIX"
