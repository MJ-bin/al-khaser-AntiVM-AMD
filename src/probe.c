// probe: dump every CPUID leaf and run the al-khaser AMD CPUID checks.
// Runs on a Linux host, or as /init inside a minimal QEMU/KVM guest.
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/kvm.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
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

// What KVM itself offers (KVM_GET_SUPPORTED_CPUID), before the VMM adjusts it.
static int dump_kvm(void)
{
    enum { MAX_ENTRIES = 256 };
    struct kvm_cpuid2 *c;
    int fd = open("/dev/kvm", O_RDWR);
    if (fd < 0) {
        perror("/dev/kvm");
        return 2;
    }
    pin_first_cpu();
    c = calloc(1, sizeof *c + MAX_ENTRIES * sizeof c->entries[0]);
    c->nent = MAX_ENTRIES;
    if (ioctl(fd, KVM_GET_SUPPORTED_CPUID, c) < 0) {
        perror("KVM_GET_SUPPORTED_CPUID");
        return 2;
    }
    printf("# KVM_GET_SUPPORTED_CPUID\n");
    for (unsigned i = 0; i < c->nent; i++) {
        const struct kvm_cpuid_entry2 *e = &c->entries[i];
        int r[4] = { (int)e->eax, (int)e->ebx, (int)e->ecx, (int)e->edx };
        print_row(e->function, e->flags & KVM_CPUID_FLAG_SIGNIFCANT_INDEX ? (int)e->index : -1, r);
    }
    free(c);
    close(fd);
    return 0;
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

// Value of "key=" on the kernel command line, or NULL.
static const char *cmdline_arg(const char *key)
{
    static char buf[4096];
    size_t n = strlen(key);
    FILE *f = fopen("/proc/cmdline", "r");
    if (!f || !fgets(buf, sizeof buf, f)) {
        if (f)
            fclose(f);
        return NULL;
    }
    fclose(f);
    for (char *t = strtok(buf, " \n"); t; t = strtok(NULL, " \n"))
        if (!strncmp(t, key, n) && t[n] == '=')
            return t + n + 1;
    return NULL;
}

static void load_modules(void)
{
    char name[256], path[300];
    FILE *f = fopen("/modules/order", "r");
    while (f && fscanf(f, "%255s", name) == 1) {
        snprintf(path, sizeof path, "/modules/%s", name);
        int fd = open(path, O_RDONLY);
        if (fd < 0 || syscall(SYS_finit_module, fd, "", 0) != 0)
            perror(path);
        if (fd >= 0)
            close(fd);
    }
    if (f)
        fclose(f);
}

// Mount the host's root file system (9p, read-only) and run al-khaser.exe
// under the host's Wine via scripts/run_alkhaser.sh from the PoC checkout.
static void run_alkhaser(const char *poc)
{
    char script[1024];
    char *const envp[] = { "PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", "HOME=/tmp", NULL };
    pid_t pid;
    load_modules();
    mkdir("/host", 0755);
    if (mount("hostroot", "/host", "9p", MS_RDONLY, "trans=virtio,version=9p2000.L,msize=512000,cache=loose") != 0) {
        perror("mount 9p hostroot");
        return;
    }
    mount("proc", "/host/proc", "proc", 0, NULL);
    mount("sysfs", "/host/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/host/dev", "devtmpfs", 0, NULL);
    // Bind the checkout to /run/poc before /tmp is replaced, so it may live under /tmp.
    mount("tmpfs", "/host/run", "tmpfs", 0, "mode=755");
    mkdir("/host/run/poc", 0755);
    snprintf(script, sizeof script, "/host%s", poc);
    if (mount(script, "/host/run/poc", NULL, MS_BIND, NULL) != 0) {
        perror(script);
        return;
    }
    mount("tmpfs", "/host/tmp", "tmpfs", 0, "mode=1777,size=80%");
    snprintf(script, sizeof script, "/run/poc/scripts/run_alkhaser.sh");
    pid = fork();
    if (pid == 0) {
        if (chroot("/host") != 0 || chdir("/tmp") != 0)
            _exit(127);
        execle("/bin/sh", "sh", script, (char *)NULL, envp);
        _exit(127);
    }
    if (pid > 0)
        waitpid(pid, NULL, 0);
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
    const char *poc = cmdline_arg("poc");
    if (poc)
        run_alkhaser(poc);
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
    if (argc >= 2 && !strcmp(argv[1], "kvm"))
        return dump_kvm();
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
    fprintf(stderr, "usage: %s dump | kvm | check [instlatx64_dump.txt]\n", argv[0]);
    return 2;
}
