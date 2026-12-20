# al-khaser: KVM detection on AMD via the SVM ASID count

Reproduction kit for the al-khaser check `kvm_cpuid_svm_asids`
(submodule `al-khaser/`, branch `kvm-cpuid-svm-asid`, part of
[ayoubfaouzi/al-khaser#313](https://github.com/ayoubfaouzi/al-khaser/issues/313)).

## The check

On AMD CPUs, `CPUID 0x8000000A` (SVM features) returns the number of ASIDs in EBX.

- QEMU hard-codes 16 whenever it exposes SVM to a guest
  (`target/i386/cpu.c`: `*ebx = 0x00000010; /* nr of ASIDs */`, same in 6.2.0 and 11.2.0).
- Real AMD CPUs report 8, 64, 32768 or 65536 (see below).

The check returns TRUE when the vendor is `AuthenticAMD`, SVM is reported in
`CPUID 0x80000001 ECX[2]`, and `CPUID 0x8000000A EBX == 16`.
This is the KVM part of section 5.31 of Graham Sutherland's paper
[Detecting virtualisation platforms using the CPUID instruction](https://poly.nomial.co.uk/files/cpuid_vm_detection.pdf).
The paper lists EBX = 8 for KVM; under QEMU the value is 16.

## Results

Host: AMD Ryzen 9 7950X (Zen 4), Linux 6.8, `kvm_amd nested=1`.
QEMU 6.2.0 (Ubuntu 22.04 package) and 11.2.0 (built from source).
Raw CPUID dumps for every run are in [`results/`](results/).

| QEMU | `-cpu` | SVM in guest | ASIDs | check |
|---|---|---|---|---|
| (bare metal) | - | yes | 32768 | not detected |
| 6.2.0 | `host`, `EPYC-Milan`, `qemu64` (with or without `+svm`) | yes | 16 | **detected** |
| 11.2.0 | `host` | yes | 16 | **detected** |
| 11.2.0 | `EPYC-Milan,+svm`, `qemu64,+svm` | yes | 16 | **detected** |
| 11.2.0 | `EPYC-Milan`, `qemu64` | no | - | not detected |

Each configuration was run with 3 and 4 vCPUs with the same result
([`results/summary.txt`](results/summary.txt)). QEMU 11.2.0 does not expose SVM
for named CPU models under KVM unless `+svm` is given, so the check needs a guest
that sees SVM (`-cpu host`, or `+svm`).

Real CPUs ([`results/real_cpus.txt`](results/real_cpus.txt)): the same check,
replayed against the public [InstLatx64](https://github.com/InstLatx64/InstLatx64)
AuthenticAMD dumps, flags 0 of 187 dumps. ASID counts seen there:

| ASIDs | dumps |
|---|---|
| 8 | 13 |
| 64 | 25 |
| 32768 | 100 |
| 65536 | 19 |

Other KVM items in the paper, checked on the same runs:
5.29 (`0x80000008` EDX) did not trigger in any run, because KVM now filters
`0x80000008` EBX. 5.36 (`0x8000001D` cache sharing larger than the vCPU count)
triggered only with QEMU 11.2.0 and 3 vCPUs. It is not part of this change
because its false-positive rate on real systems with disabled cores could not be
measured from public dumps.

## Reproduce

Requirements: AMD host with KVM (`/dev/kvm` access, e.g. the `kvm` group),
`gcc` with static glibc, `cpio`, `curl`, `python3`, `qemu-system-x86_64`.

```sh
git clone --recurse-submodules <this repository>
cd al-khaser-AntiVM-AMD
./scripts/build.sh            # probe, guest initramfs, kernel
./scripts/build_qemu.sh 11.2.0  # optional: extra QEMU version under build/
./scripts/run_matrix.sh       # bare metal + QEMU/KVM guests -> results/
./scripts/check_dumps.sh      # public real-CPU AMD dumps -> results/real_cpus.txt
```

`build.sh` uses `$KERNEL` if set, otherwise `/boot/vmlinuz-$(uname -r)` if readable,
otherwise `apt-get download linux-image-$(uname -r)`.

## How it works

- `scripts/extract_checks.sh` copies the `kvm_cpuid_*` functions verbatim from
  `al-khaser/al-khaser/AntiVM/KVM.cpp`. `src/compat.h` maps `__cpuid` and the
  Windows types, so the same source compiles on Linux.
- `src/probe.c` dumps every CPUID leaf (InstLatx64 format) and runs the check,
  either with the real `cpuid` instruction or replayed from a dump file.
  It pins itself to the first CPU, so the dumps are identical between runs on the
  same host and can be compared with `diff` against `results/`.
- In a guest, `probe` is `/init` of a one-file initramfs: it prints the dump and
  the check result on the serial console, then powers off (about 1 s per run).

## Windows

`scripts/build_alkhaser.bat` builds the submodule with `msbuild` as in al-khaser's CI.
Run `al-khaser.exe --check KVM` in a Windows guest that sees SVM.
