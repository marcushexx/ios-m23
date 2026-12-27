# Galaxy M23 5G (SM-M236B, m23xq, SM7225) port status

Verified on the phone (probe v1): boot from BOOT at EL1 with the MMU off, 16K pages, LSE
atomics, no PAC, 19.2 MHz timer, GICv3, framebuffer 0xa0000000 1080x2408 (video mode, writes
are visible at once), RAM samples from 0x120000000 to 0x15f000000, PSCI 1.1, watchdog off.

Not verified (see the log below for what has run since):
interrupts, secondary cores, UFS, touch (Novatek NT36672C on SPI, 0x888000), buttons.

Kernel RAM: 0x10c000000 + 0x74000000. No UFS node in the ADT unless `mkadt.py --ufs`.

First boot command line (one core, no storage, no board drivers, no root device):

    debug=0xc serial=3 cpus=1 keepsyms=1 -enable_kprintf_spam -noprogress wdt=-1 sweetkeys=0 sweettouch=0 sweetusb=0 sweetbattery=0 sweetlog=0

Never pass `ufsroot=userdata`, `ufsrw=1` or `sweetlog=1` while Android's data is still wanted.

Build: `shim/m23xq/build.sh`. Test: `shim/m23xq/test/run.sh`. Pack: `shim/m23xq/pack.pl`.
The kernel is built by the GitHub Actions workflow `xnu` on macos-15 with Xcode 16.4;

2026-12-26, CI run 52009253869 (macos-15, Xcode 16.4): kernel built, 83 of 83 patches applied,
sha256 d234a86428cb9b1a87c62ba1955327e622f7d060b23152a6e28b4381db24825a. In QEMU
(`shim/m23xq/test/xnu.sh`) the real loader starts it at 0x10c000000 with the phone's ADT (only
the GIC node swapped); it reaches the IOKit drivers and keeps taking timer interrupts, on
Cortex-A55 and A76, with no exception other than IRQs.

2026-12-26, first boot on the phone (boot image sha256 07025cad33a3d477012ac5e95c0f4d9f00c8321ca32af11516ba5d91edf991b1):
XNU runs and prints up to `SWEET FB: AppleCLCD 1080x2408 ... presented as 1125x2436`, the same last
line as in QEMU, with no panic on screen (seen in one photo). The hypervisor did not stop the
kernel's own page tables. Not shown by this: long uptime, timer interrupts over time, more than
one core, UFS, touch, buttons.

Correction: that first boot stopped early because of our own device tree, not for lack of a root
device. The CPU nodes said only `qcom,kryo570`, the kernel's SweetCPU driver matches
`qcom,kryo470`, so XNU waited for a CPU forever. mkadt.py now lists both; no kernel change.

Read-only UFS test (`ufs_test.c`, image sha256
1673329b700786191afb3f3e44138da979e6e5f77d08c5f8dc9263d9fe3c01d4): the loader reads the whole
`recovery` partition, compares its CRC-32 with the backup, waits 40 s, then starts XNU with
`rd=ufsroot0 ufsroot=recovery` and no write option. In QEMU's UFS device (`test/ufs.sh`, writable
disks): pass, wrong checksum and host-off cases behave, no disk byte changed, and XNU gets to
`BSD root: ufsroot0` and the expected `cannot mount root`. Not yet run on the phone.

2026-12-26, UFS test on the phone (same image, two photos): PASS. Host UFSHCI 3.0, cap 0x1587031f,
hcs 0x10f; the GPT values equal those TWRP reports; 78 MiB of `recovery` read in 3.9 s with the
backup's CRC-32. XNU then printed `cpu=0 mpidr=0x0 came alive; SGI1 OK`, `SWEET UFS: "recovery" on
LUN 0: first block 0x29400, 78 MiB, read-only, DMA at 0x10f6e0000`, `BSD root: ufsroot0` and
retried the mount as expected (4 attempts seen). Not shown: writes, more than one core, touch, buttons.

2026-12-26, iOS root image built in WSL2 (Ubuntu 26.04, iOS 16.7.16 20H392 IPSW, SHA-256 checked).
The WSL kernel has no HFS+: hfsplus.ko is built from the matching tag with gcc-13 (gcc 15 gives other
symbol CRCs) and must be loaded with insmod after each WSL start. uutils `install` rejects numeric
owners, so mkiosroot.sh needs `gnuinstall` there. A checksum rsync against Apple's images differs only
in symlink modes and re-normalised names of localized DefaultShortcuts; fsck is clean. Not booted yet.

2026-12-27, iOS root on QEMU's UFS (cpus=1): boots to userspace. After 20 min the overlay held 1468 new
files, SpringBoard's IconState.plist among them; only `aggregated` (every ~70 s) and `contactsd` (once)
wrote crash reports. The screen showed the Apple logo up to minute 15, then black; reason unknown. The
guest clock ran about 3 times too fast. Patch 0090 leaves sweetlog off: the cmdline needs `sweetlog=1`.
Phone: the same root was written to userdata and m23-ios-boot.img (4034501a, no sweetlog) to boot, both
SHA-256 verified. Not yet started there; m23-ioslog-boot.img (1f0cc39f) is the build with logging.

2026-12-27, phone: the user reports the iOS 16.7.16 LOCK SCREEN on the M23, cpus=1 (after a black screen
at about minute 16; no photo or log). `m23-ios6-boot.img` (7566301c) is the same image with
`cpus=6 sweetlog=1`; not on the phone yet. In QEMU (`test/ios.sh SECONDS 6`, cores at the phone's
MPIDRs, CPU_ON trapped by an EL2 stub) all six cores come up and userspace runs.

2026-12-27, phone, `m23-ios6-boot.img` (7566301c, SHA-256 verified on boot), cpus=6: the user reports the
lock screen after about 2 minutes, against up to about 20 with cpus=1. The first boot also did one-time setup, so
not all of the gain is necessarily from the cores.

## Touch (works)

`xnu/patches/0092-m23xq-novatek-touch.patch` adds `bsd/dev/sweet_nvt.c`: the Novatek
NT36672C, SPI over plain GPIO, polled every 8 ms, enabled by `sweettouch=2`, started
20 s after boot (`sweettouchdelay`). The IC has no flash, so the driver uploads its firmware
at every boot. That file is Samsung/Novatek property: take it from your own `recovery.img`
(`vendor/firmware/nt36672_m23xq_tianma.bin`) and pass it with `tools/mkadt.py --ufs
--touchfw=FILE`; never commit it or an image that contains it.

`shim/m23xq/test/nvt_test.c` runs the driver against a model of the bus and the IC. The model
is written from the same vendor source, so it proves the logic, not the hardware. QEMU has
neither device: keep `sweettouch=0` there.

First run on the phone (2026-12-27): iOS still reached the lock screen, touch stayed dead. The
driver stopped at its own check of `gcc_qupv3_wrap_0_s_ahb_clk` (`0x21008` = `0x8000000a`): the
clock is hardware gated (bit 1), so "off" is normal while the bus is idle. The check was wrong,
but fixing it alone would not have helped: under TWRP all traffic goes through GPI DMA (over a
thousand `gpi_dma800000` interrupts, none from `spi_geni`), which the vendor driver only uses
when the FIFO interface is disabled. The driver now drives the four pins as GPIO instead.

Second run (same day, GPIO version, boot image sha256 `f022b1d0...`): touch works on the iOS
lock screen, as reported by the owner. Not measured: upload time, CPU cost, long runs, sleep.

## Buttons (work)

2026-12-27: power, volume up and volume down all work on the phone (user report,
kernel built from 498999d).

`xnu/patches/0093-m23xq-keys.patch`: power and volume-down are the PM6350 PON inputs (same as
sweet), volume-up is PM6350 GPIO2 (SID 0, peripheral `0xc1`) instead of PM6150L. Reads only.
Enable with `sweetkeys=1`.
