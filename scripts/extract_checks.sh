#!/usr/bin/env bash
# Print the AMD CPUID checks from al-khaser's KVM.cpp plus a name/function table.
set -euo pipefail
awk '
  /^(static )?BOOL [a-z0-9_]*cpuid[a-z0-9_]*\(.*\)$/ { grab = 1 }
  grab { print }
  grab && /^}/ { grab = 0; print "" }
' "$1"
echo 'static const struct { const char *name; BOOL (*fn)(void); } alkhaser_checks[] = {'
grep -oE '^BOOL kvm_cpuid_[a-z0-9_]+' "$1" | sed -E 's/^BOOL (.*)/\t{ "\1", \1 },/'
echo '	{ NULL, NULL }'
echo '};'
