#!/usr/bin/env bash
# Build a pinned upstream QEMU (x86_64 system emulator only) into build/qemu-<ver>.
set -euo pipefail
VER="${1:-11.2.0}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/qemu-$VER"
SRC="$ROOT/build/src"
mkdir -p "$SRC"
cd "$SRC"
[ -f "qemu-$VER.tar.xz" ] || curl -fL -o "qemu-$VER.tar.xz" "https://download.qemu.org/qemu-$VER.tar.xz"
[ -d "qemu-$VER" ] || tar xf "qemu-$VER.tar.xz"
cd "qemu-$VER"
./configure --prefix="$OUT" ${PYTHON:+--python="$PYTHON"} --target-list=x86_64-softmmu \
  --enable-kvm --enable-virtfs \
  --disable-docs --disable-werror --disable-user --disable-slirp \
  --disable-gtk --disable-sdl --disable-vnc --disable-opengl --disable-spice
make -j"$(nproc)"
make install
"$OUT/bin/qemu-system-x86_64" --version | head -1
