#!/usr/bin/env bash
# Build the static probe, extract the al-khaser checks, and pack the guest initramfs.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$ROOT/build"
mkdir -p "$B/stage" "$B/kernel"

SRC_CPP="$ROOT/al-khaser/al-khaser/AntiVM/KVM.cpp"
if [ -f "$SRC_CPP" ]; then
  "$ROOT/scripts/extract_checks.sh" "$SRC_CPP" > "$B/alkhaser_checks.inc"
else
  rm -f "$B/alkhaser_checks.inc"
  echo "warning: $SRC_CPP not found (run: git submodule update --init); building without checks" >&2
fi
gcc -static -O2 -Wall -I"$ROOT/src" -I"$B" -o "$B/probe" "$ROOT/src/probe.c"

cp "$B/probe" "$B/stage/init"
(cd "$B/stage" && echo init | cpio -o -H newc -R 0:0 --quiet) > "$B/initramfs.cpio"

if [ -n "${KERNEL:-}" ]; then
  cp "$KERNEL" "$B/vmlinuz"
elif [ -r "/boot/vmlinuz-$(uname -r)" ]; then
  cp "/boot/vmlinuz-$(uname -r)" "$B/vmlinuz"
elif [ ! -f "$B/vmlinuz" ]; then
  (cd "$B/kernel" && apt-get download "linux-image-$(uname -r)" && dpkg-deb -x linux-image-*.deb x)
  cp "$B"/kernel/x/boot/vmlinuz-* "$B/vmlinuz"
fi
echo "built: $B/probe $B/initramfs.cpio $B/vmlinuz"
