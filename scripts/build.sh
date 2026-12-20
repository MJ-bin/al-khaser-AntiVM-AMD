#!/usr/bin/env bash
# Build the static probe, fetch the released al-khaser.exe, and pack the guest initramfs
# (probe as /init plus the 9p kernel modules used to mount the host root in the guest).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$ROOT/build"
KVER="${KVER:-$(uname -r)}"
ALKHASER_URL="${ALKHASER_URL:-https://github.com/MJ-bin/al-khaser-AntiVM-AMD/releases/download/al-khaser-000b3a9/al-khaser_x64.exe}"
ALKHASER_SHA256=518c5bf60237c888029a9d9bae9879f6a14138abee8e3815981247046f4541ef
rm -rf "$B/stage"
mkdir -p "$B/stage/modules" "$B/kernel"

SRC_CPP="$ROOT/al-khaser/al-khaser/AntiVM/KVM.cpp"
if [ -f "$SRC_CPP" ]; then
  "$ROOT/scripts/extract_checks.sh" "$SRC_CPP" > "$B/alkhaser_checks.inc"
else
  rm -f "$B/alkhaser_checks.inc"
  echo "warning: $SRC_CPP not found (run: git submodule update --init); building without checks" >&2
fi
gcc -static -O2 -Wall -I"$ROOT/src" -I"$B" -o "$B/probe" "$ROOT/src/probe.c"

[ -f "$B/al-khaser_x64.exe" ] || curl -fL -o "$B/al-khaser_x64.exe" "$ALKHASER_URL"
echo "$ALKHASER_SHA256  $B/al-khaser_x64.exe" | sha256sum -c --quiet

if [ -n "${KERNEL:-}" ]; then
  cp "$KERNEL" "$B/vmlinuz"
elif [ -r "/boot/vmlinuz-$KVER" ]; then
  cp "/boot/vmlinuz-$KVER" "$B/vmlinuz"
elif [ ! -f "$B/vmlinuz" ]; then
  (cd "$B/kernel" && apt-get download "linux-image-$KVER" && dpkg-deb -x linux-image-*.deb x)
  cp "$B"/kernel/x/boot/vmlinuz-* "$B/vmlinuz"
fi

for m in 9p 9pnet_virtio; do modprobe -S "$KVER" --show-depends "$m"; done \
  | awk '$1 == "insmod" && !seen[$2]++ {print $2}' | while read -r ko; do
    name="$(basename "$ko" | sed -E 's/\.(zst|xz|gz)$//')"
    case "$ko" in
      *.zst) zstd -dcq "$ko" ;; *.xz) xz -dc "$ko" ;; *.gz) gzip -dc "$ko" ;; *) cat "$ko" ;;
    esac > "$B/stage/modules/$name"
    echo "$name" >> "$B/stage/modules/order"
  done

cp "$B/probe" "$B/stage/init"
(cd "$B/stage" && find . -mindepth 1 | sed 's#^\./##' | cpio -o -H newc -R 0:0 --quiet) > "$B/initramfs.cpio"
echo "built: $B/probe $B/initramfs.cpio $B/vmlinuz (modules from $KVER: $(tr '\n' ' ' < "$B/stage/modules/order"))"
