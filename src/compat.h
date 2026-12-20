// Minimal Windows/MSVC shims so al-khaser CPUID check functions compile on Linux.
#pragma once
#include <string.h>

typedef int BOOL;
typedef int INT;
typedef unsigned int UINT;
typedef unsigned int DWORD;
typedef char CHAR;
#define TRUE 1
#define FALSE 0

extern void (*compat_cpuid_backend)(int r[4], int leaf, int sub);
#define __cpuid(r, leaf) compat_cpuid_backend((r), (int)(leaf), 0)
#define __cpuidex(r, leaf, sub) compat_cpuid_backend((r), (int)(leaf), (int)(sub))
