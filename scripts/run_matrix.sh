#!/usr/bin/env bash
# Run the probe and al-khaser.exe (Wine) on the host, read KVM's own CPUID table, and repeat
# inside QEMU/KVM guests that see the host root read-only over 9p. Raw output goes to results/.
# Usage: scripts/run_matrix.sh [qemu-system-x86_64 ...]   (default: build/qemu-*/bin)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$ROOT/build"; R="$ROOT/results"
CPUS="${CPUS:-host EPYC-Milan qemu64 EPYC-Milan,+svm qemu64,+svm}"
SMPS="${SMPS:-3 4}"
mkdir -p "$R"
exec > >(tee "$R/summary.txt")

if [ "$#" -eq 0 ]; then
  for q in "$B"/qemu-*/bin/qemu-system-x86_64; do [ -x "$q" ] && set -- "$@" "$q"; done
  [ "$#" -gt 0 ] || { echo "no QEMU under build/; run scripts/build_qemu.sh <version>" >&2; exit 2; }
fi

# Verdict of the ASID check: "<probe> <al-khaser.exe>"
verdicts() {
  local p a
  p="$(sed -n '/^=== CHECKS BEGIN/,/^=== CHECKS END/p' "$1" | awk '/kvm_cpuid_svm_asids/ {print ($2 == "[" ? $3 : $2)}')"
  a="$(sed -n '/^=== ALKHASER BEGIN/,/^=== ALKHASER END/p' "$1" | awk '/SVM ASID count/ {print $(NF-1)}')"
  echo "${p:--} ${a:--}"
}

{ echo "# host: $(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ //'), kernel $(uname -r)"
  "$B/probe" dump
  echo "=== CHECKS BEGIN"; "$B/probe" check || true; echo "=== CHECKS END"
  "$ROOT/scripts/run_alkhaser.sh"; } 2>&1 | tr -d '\r' > "$R/host.txt"
"$B/probe" kvm > "$R/kvm_supported.txt"

printf '%-8s %-16s %-4s %-6s %s\n' qemu cpu smp probe al-khaser.exe
printf '%-8s %-16s %-4s %-6s %s\n' - "(bare metal)" - $(verdicts "$R/host.txt")
for q in "$@"; do
  ver="$("$q" --version | awk 'NR==1 && match($0, /[0-9]+\.[0-9]+\.[0-9]+/) {print substr($0, RSTART, RLENGTH)}')"
  mkdir -p "$R/qemu-$ver"
  for cpu in $CPUS; do
    for smp in $SMPS; do
      out="$R/qemu-$ver/${cpu//[,+]/_}_smp$smp.txt"
      { echo "# qemu $ver -accel kvm -cpu $cpu -smp $smp, host kernel $(uname -r)"
        timeout 600 "$q" -accel kvm -cpu "$cpu" -smp "$smp" -m 4096 \
          -kernel "$B/vmlinuz" -initrd "$B/initramfs.cpio" \
          -append "console=ttyS0 quiet panic=-1 poc=$ROOT" \
          -virtfs local,path=/,mount_tag=hostroot,security_model=none,readonly=on \
          -display none -serial stdio -nodefaults -no-reboot 2>&1 \
          | tr -d '\r' | sed -n '/^=== DUMP BEGIN/,/^=== ALKHASER END/p' | sed '/^=== DUMP/d'
      } > "$out"
      printf '%-8s %-16s %-4s %-6s %s\n' "$ver" "$cpu" "$smp" $(verdicts "$out")
    done
  done
done
