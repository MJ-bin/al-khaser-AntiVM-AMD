#!/usr/bin/env bash
# Replay the al-khaser checks against public real-CPU CPUID dumps (InstLatx64, AuthenticAMD).
# Dumps are downloaded at run time and not redistributed.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
D="$ROOT/build/instlatx64"
mkdir -p "$D"
mkdir -p "$ROOT/results"
exec > >(tee "$ROOT/results/real_cpus.txt")
if [ ! -f "$D/.done" ]; then
  curl -fsSL "https://api.github.com/repos/InstLatx64/InstLatx64/git/trees/master?recursive=1" \
    | python3 -c 'import json,re,sys; [print(t["path"]) for t in json.load(sys.stdin)["tree"] if re.fullmatch(r"AuthenticAMD/.*_CPUID[0-9]*\.txt", t["path"])]' \
    | sed 's/ /%20/g; s#^#https://raw.githubusercontent.com/InstLatx64/InstLatx64/master/#' \
    | (cd "$D" && xargs -n 20 -P 8 curl -fsS --remote-name-all)
  touch "$D/.done"
fi

real=0; vm=0; flagged=0; unparsed=0; asids=()
for f in "$D"/*_CPUID*.txt; do
  leaf1="$(grep -m1 '^CPUID 00000001:' "$f" || true)"
  [ -n "$leaf1" ] || continue
  ecx="0x$(echo "$leaf1" | tr '-' ' ' | awk '{print $5}' || true)"
  if (( (ecx >> 31) & 1 )); then vm=$((vm + 1)); continue; fi
  real=$((real + 1))
  e1="$(grep -m1 '^CPUID 80000001:' "$f" | tr '-' ' ' | awk '{print $5}' || true)"
  svm="$(grep -m1 '^CPUID 8000000A:' "$f" | tr '-' ' ' | awk '{print $4}' || true)"
  [ -n "$e1" ] && [ -n "$svm" ] && (( (0x$e1 >> 2) & 1 )) && asids+=("$((0x$svm))")
  rc=0; out="$("$ROOT/build/probe" check "$f" 2>&1)" || rc=$?
  case $rc in
    0) ;;
    1) flagged=$((flagged + 1)); echo "FLAGGED $(basename "$f"): $(echo "$out" | awk '/BAD/{print $1}' | paste -sd, -)" ;;
    *) unparsed=$((unparsed + 1)); echo "UNPARSED $(basename "$f")" ;;
  esac
done
echo "real-CPU AMD dumps: $real, flagged: $flagged, unparsed: $unparsed (skipped $vm dumps taken under a hypervisor)"
echo "SVM ASID counts (CPUID 0x8000000A EBX) reported by these CPUs:"
printf '%s\n' "${asids[@]}" | sort -n | uniq -c | awk '{printf "  %6d ASIDs: %d dumps\n", $2, $1}'
