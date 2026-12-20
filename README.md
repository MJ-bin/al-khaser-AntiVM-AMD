# al-khaser: KVM detection on AMD via the SVM ASID count

Reproduction kit for the al-khaser check `kvm_cpuid_svm_asids`
(submodule `al-khaser/`, branch `kvm-cpuid-svm-asid`, part of
[ayoubfaouzi/al-khaser#313](https://github.com/ayoubfaouzi/al-khaser/issues/313)),
based on section 5.31 of
[Detecting virtualisation platforms using the CPUID instruction](https://poly.nomial.co.uk/files/cpuid_vm_detection.pdf).

## Check

| step | CPUID | condition |
|---|---|---|
| 1 | `0x0` | vendor is `AuthenticAMD` |
| 2 | `0x80000001` ECX[2] | SVM = 1 |
| 3 | `0x8000000A` EBX | ASID count = 16 → KVM |

## Run

```sh
git clone --recurse-submodules https://github.com/MJ-bin/al-khaser-AntiVM-AMD && cd al-khaser-AntiVM-AMD
./scripts/build_qemu.sh 6.2.0    # QEMU from source -> build/qemu-6.2.0
./scripts/build_qemu.sh 11.2.0
./scripts/build.sh               # probe, al-khaser.exe (release), guest initramfs and kernel
./scripts/run_matrix.sh          # bare metal, KVM, QEMU/KVM guests -> results/
./scripts/check_dumps.sh         # public real-CPU AMD dumps -> results/real_cpus.txt
```

```sh
./build/probe dump               # full CPUID dump
./build/probe kvm                # KVM_GET_SUPPORTED_CPUID
./build/probe check [dump.txt]   # the check, live or replayed from a dump
./scripts/run_alkhaser.sh        # al-khaser.exe --check KVM under Wine
```

| requirement | |
|---|---|
| host | AMD CPU, `/dev/kvm` access (e.g. `kvm` group), 4 GB free RAM per guest |
| tools | gcc with static glibc, cpio, curl, python3, QEMU build dependencies (ninja, glib, pixman; `libcap-ng-dev` for 9p in QEMU 6.2) |
| Wine | `wine` in `PATH` (tested: 11.0). Guests use the host's Wine through a read-only 9p share of `/` |
| guest kernel | `/boot/vmlinuz-$(uname -r)` (or `$KERNEL`, or `apt-get download`) with 9p modules from `/lib/modules/$(uname -r)` |
| al-khaser.exe | release [`al-khaser-000b3a9`](https://github.com/MJ-bin/al-khaser-AntiVM-AMD/releases/tag/al-khaser-000b3a9): submodule commit `000b3a9`, MSVC 14.44 (v143), `MSBuild.exe /m /p:Platform=x64 /p:Configuration=Release al-khaser.sln` as in al-khaser's CI. `build.sh` checks its SHA256 |

## Results

Ryzen 9 7950X, Linux 6.8 (`kvm_amd nested=1`), QEMU built from source, Wine 11.0.
3 and 4 vCPUs gave the same result ([`results/summary.txt`](results/summary.txt)).
Under KVM, QEMU hides SVM from named CPU models unless `+svm` is given, so the check needs a guest that sees SVM.

| environment | `-cpu` | SVM in guest | ASIDs | probe | al-khaser.exe |
|---|---|---|---|---|---|
| bare metal | - | yes | 32768 | not detected | not detected |
| QEMU 6.2.0, 11.2.0 | `host`, `EPYC-Milan,+svm`, `qemu64,+svm` | yes | 16 | **detected** | **detected** |
| QEMU 6.2.0, 11.2.0 | `EPYC-Milan`, `qemu64` | no (hidden by QEMU) | - | not detected | not detected |

| public real AMD dumps ([`results/real_cpus.txt`](results/real_cpus.txt)) | |
|---|---|
| dumps / false positives | 187 / 0 |
| ASID counts | 8: 13, 64: 25, 32768: 100, 65536: 19 |

## Why 16 and not 8 (paper 5.31)

```sh
grep -h 8000000A results/kvm_supported.txt results/qemu-6.2.0/host_smp3.txt
```

| layer | `0x8000000A` | EBX | source (versions checked) |
|---|---|---|---|
| KVM | `00000001-00000008-00000000-1201147B` | 8 | `arch/x86/kvm/cpuid.c`: `entry->ebx = 8` (Linux 5.4, 6.8, 6.10) |
| QEMU guest | `00000001-00000010-00000000-1001147B` | 16 | `target/i386/cpu.c`: `*ebx = 0x00000010` (QEMU 1.0 to 11.2.0) |

QEMU overwrites KVM's value, so a QEMU guest never reports 8.
8 also occurs on real CPUs, so it is not used. VMMs other than QEMU were not measured.

## Other KVM items in the paper

```sh
grep -h 80000008 results/host.txt results/kvm_supported.txt results/qemu-6.2.0/host_smp3.txt
```

| item | result | reason |
|---|---|---|
| 5.29 EBX rule | not triggered | KVM clears some of the bits (bare metal `191EF257`, KVM `1302D205`) |
| 5.29 ECX[7:0] rule | not triggered | KVM keeps the host value (`0x1F`); QEMU overwrites it with vCPUs - 1 |
| 5.36 | triggered only with QEMU 11.2.0 and 3 vCPUs | false-positive rate on real CPUs not measurable, so not included |

## Layout

| file | role |
|---|---|
| `src/probe.c`, `src/compat.h` | CPUID dump, check and replay. Pinned to the first CPU, so `diff` against `results/` works on the same host. As the guest `/init` it mounts the host root (9p, read-only), runs `run_alkhaser.sh`, then powers off |
| `scripts/extract_checks.sh` | copies the `kvm_cpuid_*` functions verbatim from the submodule's `KVM.cpp` |
| `scripts/run_alkhaser.sh` | `al-khaser.exe --check KVM` under Wine in a fresh prefix, on the host and in guests |
