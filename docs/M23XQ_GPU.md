# GPU on the M23: comparison and plan

2026-12-27. Stage 0 is written (patch 0094) and host-tested; no GPU code has run
on the M23.
Results of the other two projects are their authors' own reports.

## Sources

- `frokfrdk/ios-sweet`, branch `sunfish` at d0750fb (Pixel 4a, Adreno 618, MIT):
  staged kernel driver (patches 0094-0121), UI through OpenGL ES on Mesa.
- `limonetexd/ios-sweet`, branch `gpu` at b06900a (Redmi Note 10 Pro, Adreno 618,
  MIT): Metal plug-in, partially working and slow by its own README.
- Samsung's sm7225 kernel source and the M23's own device tree.

## Pixel 4a against M23

| | Pixel 4a | M23 |
|---|---|---|
| GPU, chip id | Adreno 618, 0x06010800 | Adreno 619, 0x06010900 |
| GPU base | 0x05000000 | 0x03d00000 |
| GMU / SMMU / GPUCC / CX misc | base + 0x6a000 / 0x40000 / 0x90000 / 0x9e000 | same offsets |
| PDC cfg / seq | 0x0b290000 / 0x0b490000 | same |
| SMMU stream ids (user, secure, GMU) | 0, 2, 4/5 | same |
| GMEM | 512 KiB | 512 KiB |
| GMU firmware | a618_gmu.bin | a619_gmu.bin (32768 bytes) |
| SQE firmware | a630_sqe.fw | a630_sqe.fw (32264 bytes) |
| Zap firmware, PAS id | a615_zap, 13 | a615_zap, 13 |
| Zap memory | 0x97715000 | 0x8b715400, size 0x2000 |
| GCC cfg_ahb / memnoc / snoc_dvm / ddrss axi | 0x71004 / 0x7100c / 0x71018 / 0x4452c | 0x45004 / 0x4500c / 0x45014 / 0x2d038 |
| GPLL0 votes | 0x52004 bits 15, 16 | 0x52008 bits 7, 8 |
| GPU PLL0 L / alpha | 0x12 / 0xc000 | 0x1a / 0x5aaa |
| Lowest GPU clock | 180 MHz | 253 MHz |

In Samsung's driver the 618 and 619 core entries differ only in the revision,
the GMU minor version (7 against 10) and the GMU firmware name.

The firmware was copied read-only from the phone to `research/m23-gpu/fw`
(gitignored, proprietary). SHA-256 of all six files matches the phone.

## Open questions

- Does Samsung's hypervisor let EL1 touch the GPU block and its SMMU? (GCC, gpucc,
  GMU and cx_misc are allowed: see stage 1.)
- Does TrustZone accept the zap load from our kernel?
- The zap address is not page aligned, unlike the Pixel's.
- GCC debug/misc offsets still need checking (RPMh levels and speed bin: see stage 0).
- Whether the Pixel's GPU memory map fits the M23 RAM layout.

## Order of work

0. Firmware delivery and log only; no GPU register access.
1. GPU clocks and always-on side, register reads.
2. GMU firmware powers the GPU.
3. SMMU. 4. Command processor. 5. Zap shader.
6. Kernel service and user client.
7. OpenGL ES through Mesa in backboardd (changes the iOS root).
8. Metal, only after 7 works.

Each stage is behind the boot-arg `sweetgpu=N`; without it the GPU is untouched.

## Stage 0 (patch 0094, works on the phone)

- `sweetgpu=1` starts it 60 s after boot. It checks the firmware, lists cmd-db
  and reads the speed bin. It writes no register and touches no GPU block.
- cmd-db: the M23's device tree names the RAM itself, 0x80860000 + 0x20000. The
  Pixel and sweet read a locator at 0x0c3f000c, which this tree does not have.
- Speed bin: byte 0x786015. TWRP offers at most 800 MHz, so 169 is expected.
- Firmware goes in with `mkpayload.py --blob GPU-SQE=... --blob GPU-GMU=...
  --blob GPU-ZAP-MDT=... --blob GPU-ZAP-B02=...` (packer change from
  `frokfrdk/ios-sweet`, MIT).
- `shim/m23xq/test/gpu_test.c` runs the real code on fake, read-only registers.

Phone run, 2026-12-27: `stage 0 done`, iOS kept running.

- All four firmware blobs arrived intact (hashes equal the files, headers ok).
- cmd-db at 0x80860000 is valid (magic 0x0c0330db). RSC drv 2, 8 TCS, 16 commands.
- cx.lvl 0x30000: 0 16 64 128 192 256 384. mx.lvl 0x30010: 0 16 64 128 192 256 320 384.
- gfx.lvl 0x30050: 0 64 128 192 256 320 384 416.
- Speed bin 169, 800 MHz maximum.
- No GPU register was touched, so the hypervisor question is still open.
- Same log: driverkitd is killed repeatedly (signal 9); cause not examined.

## Stage 1 (patch 0095, works on the phone)

- `sweetgpu=2` runs stage 0, then powers the CX side: CX GDSC, GPLL0 votes and
  three GCC branches, GMU clock at 200 MHz, four gpucc branches. Then it reads
  GMU registers, the always-on counter, ITCM and cx_misc. `sweetgpu=1` is
  unchanged. The GPU block at 0x3d00000 and the GX side stay untouched.
- Derived from the Pixel's stage 1 (`frokfrdk/ios-sweet` 0095 and 0096, MIT);
  addresses and bits from Samsung's gcc-lagoon.c, gpucc-lagoon.c and the live
  device tree. Lagoon has no cx_apb branch.
- Samsung's kernel also sets GCC_GPU_MISC bits 1:0; this stage only logs them.
- No CX voltage vote is made; it relies on the level the bootloader left.
- Success: always-on counter advances by about 19200 per millisecond.
- A "next:" line with no result after it marks where the bus hung or the
  hypervisor refused the access. That may also reboot the phone.
- `gpu_test.c` simulates these registers from the vendor drivers. It cannot
  show what the hypervisor allows.

Phone run, 2026-12-27: `stage 1 done`, iOS kept running.

- CX GDSC on (hw_ctrl 0x80001fe0). ddrss_gpu_axi, memnoc_gfx, snoc_dvm_gfx, cxo
  and cx_gmu report running; GMU clock source set to 200 MHz.
- GMU registers answer: CM3_SYSRESET 1 (held in reset), SPTPRAC status 0xd4 (GX
  power and clock off), RPMH_POWER_STATE 0xf.
- Always-on counter: +21970 around a 1 ms delay, so the GMU block is clocked.
- ITCM is readable and holds leftover data, not our firmware.
- gpu_cc_cx_snoc_dvm (0x108c) read 0 before and after the enable write, so that
  write had no effect. Cause unknown; the stage does not depend on it.
- GCC_GPU_MISC reads 0; Samsung's kernel sets bits 1:0 there.
- Not touched yet: GPU block, GX, GPU SMMU, writes to the GMU.
