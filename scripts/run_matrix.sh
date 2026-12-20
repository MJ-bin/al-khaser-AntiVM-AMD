#!/usr/bin/env bash
# Run the probe on the host and in QEMU/KVM guests; save raw output to results/.
# Usage: scripts/run_matrix.sh [qemu-system-x86_64 ...]   (default: system QEMU + build/qemu-*)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$ROOT/build"; R="$ROOT/results"
CPUS="${CPUS:-host EPYC-Milan qemu64 EPYC-Milan,+svm qemu64,+svm}"
SMPS="${SMPS:-3 4}"
mkdir -p "$R"
exec > >(tee "$R/summary.txt")

if [ "$#" -eq 0 ]; then
  set -- "$(command -v qemu-system-x86_64)"
  for q in "$B"/qemu-*/bin/qemu-system-x86_64; do [ -x "$q" ] && set -- "$@" "$q"; done
fi

{ echo "# host: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ //'), kernel $(uname -r)"
  "$B/probe" dump
  echo "=== CHECKS BEGIN"; "$B/probe" check || true; echo "=== CHECKS END"; } > "$R/host.txt"

printf '%-8s %-16s %-4s %s\n' qemu cpu smp detected-by
for q in "$@"; do
  ver="$("$q" --version | awk 'NR==1 && match($0, /[0-9]+\.[0-9]+\.[0-9]+/) {print substr($0, RSTART, RLENGTH)}')"
  mkdir -p "$R/qemu-$ver"
  for cpu in $CPUS; do
    for smp in $SMPS; do
      out="$R/qemu-$ver/${cpu//[,+]/_}_smp$smp.txt"
      { echo "# qemu $ver -accel kvm -cpu $cpu -smp $smp, host kernel $(uname -r)"
        timeout 120 "$q" -accel kvm -cpu "$cpu" -smp "$smp" -m 256 \
          -kernel "$B/vmlinuz" -initrd "$B/initramfs.cpio" \
          -append "console=ttyS0 quiet panic=-1" \
          -display none -serial stdio -nodefaults -no-reboot 2>&1 \
          | tr -d '\r' | sed -n '/^=== DUMP BEGIN/,/^=== CHECKS END/p' | sed '/^=== DUMP/d'
      } > "$out"
      hits="$(sed -n '/^=== CHECKS BEGIN/,/^=== CHECKS END/p' "$out" | awk '/BAD/{print $1}' | paste -sd, -)"
      printf '%-8s %-16s %-4s %s\n' "$ver" "$cpu" "$smp" "${hits:--}"
    done
  done
done
