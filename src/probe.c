// probe: dump every CPUID leaf and run the al-khaser AMD CPUID checks.
// Runs on a Linux host, or as /init inside a minimal QEMU/KVM guest.
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <unistd.h>

#include "compat.h"

static void cpuid_live(int r[4], int leaf, int sub)
{
    __asm__ volatile("cpuid"
                     : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3])
                     : "a"(leaf), "c"(sub));
}

// Replay backend: answers CPUID from a dump in InstLatx64 format
// ("CPUID 80000008: 00003030-191EF257-0000400B-00010000 [SL 00]"; older dumps use spaces).
#define MAX_ROWS 4096
static struct row { unsigned leaf, sub, sl, r[4]; } rows[MAX_ROWS];
static int nrows;

static int load_dump(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[512];
    int seen0 = 0;
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f) && nrows < MAX_ROWS) {
        struct row *w = &rows[nrows];
        char *sl;
        if (sscanf(line, "CPUID %8x: %8x%*[- ]%8x%*[- ]%8x%*[- ]%8x", &w->leaf, &w->r[0], &w->r[1], &w->r[2], &w->r[3]) != 5)
            continue;
        if (w->leaf == 0 && seen0++)
            break;  // only the first logical CPU
        sl = strstr(line, "[SL ");
        w->sl = sl != NULL;
        w->sub = sl ? (unsigned)strtoul(sl + 4, NULL, 16) : 0;
        nrows++;
    }
    fclose(f);
    return nrows ? 0 : -1;
}

static void cpuid_replay(int r[4], int leaf, int sub)
{
    memset(r, 0, 4 * sizeof(int));
    for (int i = 0; i < nrows; i++) {
        if (rows[i].leaf != (unsigned)leaf || (rows[i].sl && rows[i].sub != (unsigned)sub))
            continue;
        memcpy(r, rows[i].r, 4 * sizeof(int));
        return;
    }
}

void (*compat_cpuid_backend)(int r[4], int leaf, int sub) = cpuid_live;

static int is_topology_leaf(unsigned leaf)
{
    return leaf == 0xB || leaf == 0x1F || leaf == 0x80000026;
}

static void print_row(unsigned leaf, int sub, const int r[4])
{
    printf("CPUID %08X: %08X-%08X-%08X-%08X", leaf, r[0], r[1], r[2], r[3]);
    if (sub >= 0)
        printf(" [SL %02X]", sub);
    putchar('\n');
}

static void dump_leaf(unsigned leaf)
{
    int r0[4], r[4], varies = 0;
    cpuid_live(r0, leaf, 0);
    for (int s = 1; s < 4 && !varies; s++) {
        cpuid_live(r, leaf, s);
        varies = memcmp(r, r0, sizeof r);
    }
    if (!varies) {
        print_row(leaf, -1, r0);
        return;
    }
    for (int s = 0; s < 64; s++) {
        cpuid_live(r, leaf, s);
        if (is_topology_leaf(leaf)) {
            print_row(leaf, s, r);
            if (((r[2] >> 8) & 0xff) == 0)
                break;
            continue;
        }
        if (r[0] | r[1] | r[2] | r[3])
            print_row(leaf, s, r);
    }
}

static void dump_range(unsigned base, unsigned cap)
{
    int r[4];
    unsigned max;
    cpuid_live(r, base, 0);
    max = (unsigned)r[0];
    if (max < base || max > base + cap)
        max = base;
    for (unsigned leaf = base; leaf <= max; leaf++)
        dump_leaf(leaf);
}

static int logical_cpus(void)
{
    cpu_set_t set;
    return sched_getaffinity(0, sizeof set, &set) == 0 ? CPU_COUNT(&set) : (int)sysconf(_SC_NPROCESSORS_ONLN);
}

// APIC ID fields depend on the CPU that executes CPUID; pin to the first one
// so dumps are comparable between runs.
static void pin_first_cpu(void)
{
    cpu_set_t set, one;
    if (sched_getaffinity(0, sizeof set, &set) != 0)
        return;
    for (int c = 0; c < CPU_SETSIZE; c++) {
        if (CPU_ISSET(c, &set)) {
            CPU_ZERO(&one);
            CPU_SET(c, &one);
            sched_setaffinity(0, sizeof one, &one);
            return;
        }
    }
}

static void dump_all(void)
{
    int r[4], ncpu = logical_cpus();
    char vendor[13] = { 0 };
    pin_first_cpu();
    cpuid_live(r, 0, 0);
    memcpy(vendor, &r[1], 4);
    memcpy(vendor + 4, &r[3], 4);
    memcpy(vendor + 8, &r[2], 4);
    printf("# vendor=%s logical_cpus=%d\n", vendor, ncpu);
    dump_range(0x00000000, 0xff);
    dump_range(0x40000000, 0xff);
    dump_range(0x80000000, 0xff);
}

#if __has_include("alkhaser_checks.inc")
#include "alkhaser_checks.inc"
#else
static const struct { const char *name; BOOL (*fn)(void); } alkhaser_checks[] = { { NULL, NULL } };
#endif

static int run_checks(void)
{
    int hits = 0;
    for (int i = 0; alkhaser_checks[i].name; i++) {
        BOOL r = alkhaser_checks[i].fn();
        hits += r == TRUE;
        printf("%-40s %s\n", alkhaser_checks[i].name, r == TRUE ? "[ BAD  ]" : "[ GOOD ]");
    }
    return hits;
}

static void init_guest(void)
{
    int fd;
    mkdir("/dev", 0755);
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mkdir("/proc", 0755);
    mount("proc", "/proc", "proc", 0, NULL);
    mkdir("/sys", 0755);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    fd = open("/dev/console", O_RDWR);
    if (fd >= 0) {
        dup2(fd, 0);
        dup2(fd, 1);
        dup2(fd, 2);
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("=== DUMP BEGIN\n");
    dump_all();
    printf("=== DUMP END\n=== CHECKS BEGIN\n");
    run_checks();
    printf("=== CHECKS END\n");
    fflush(stdout);
    sync();
    reboot(RB_POWER_OFF);
    for (;;)
        pause();
}

int main(int argc, char **argv)
{
    if (getpid() == 1)
        init_guest();
    if (argc >= 2 && !strcmp(argv[1], "dump")) {
        dump_all();
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "check")) {
        if (argc >= 3) {
            if (load_dump(argv[2]) != 0) {
                fprintf(stderr, "cannot read dump: %s\n", argv[2]);
                return 2;
            }
            compat_cpuid_backend = cpuid_replay;
        }
        return run_checks() ? 1 : 0;
    }
    fprintf(stderr, "usage: %s dump | check [instlatx64_dump.txt]\n", argv[0]);
    return 2;
}
