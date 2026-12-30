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
| Zap memory | 0x97715000 | 0xf0d00000, size 0x1000 (see stage 5) |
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

## Stage 2 (patch 0096, works on the phone, all steps)

- `sweetgpu=3` runs stages 0 and 1, then lets the GMU firmware power GX, the
  drawing part. On the Pixel the core clock never ran when the CPU drove GX, so
  that route is skipped.
- `sweetgmu=N` stops after step 2.N; the default 0 only reads:
  0 survey, 1 GMU memory and an SMMU bank, 2 RSCC/PDC microcode, 3 firmware
  start, 4 GX rail, 5 HFI messages, 6 GPU held on, 253 MHz vote and first GX reads.
  One kernel covers all steps; only the boot-args change.
- Derived from the Pixel's `sweet_gmu.c` and `sweet_smmu.c`
  (`frokfrdk/ios-sweet` 0100 to 0105, MIT), with its later fixes included.
- Checked against Samsung's adreno_a6xx_gmu.c, kgsl_gmu.c and kgsl_hfi.c: a619
  takes the same a615-family paths as a618. Different here: block addresses,
  chip id 0x06019000, firmware 1.10, clock-counter registers (debugcc-lagoon.c),
  and the frequency table for speed bin 169 (253 to 800 MHz).
- xo.lvl is 0x300a0 on this phone (Pixel 0x30090). It and the bus addresses are
  looked up in cmd-db.
- The packer needs one more blob: `--blob GPU-GMU-MEM=` 1 MiB of zeros.
- `gpu_test.c` runs all seven steps against a model GMU and SMMU, and ten
  injected failures; each stops at the expected step. The model follows the
  vendor source, so it cannot show what the hypervisor or real firmware does.
- Risks on the phone: the hypervisor may refuse SMMU stream setup or PDC writes
  (hang or reboot). Step 4 is the first to change GPU voltage.

Phone run, 2026-12-27, `sweetgmu=0`: `stage 2 done at 2.0`, iOS kept running.

- GPU SMMU is readable and on (sCR0 0x00200626, unmatched streams fault): 5
  stream-match groups, all free; 5 context banks, all empty; 36-bit output,
  stage 1 and 4K tables present. No latched fault.
- GMU held in reset, RSCC idle with the boot firmware's preset addresses, no
  sequencer code loaded.
- GPU PDC is readable: ENABLE_PDC 0x100, no sequence or commands yet.
- GX is off: gx_gdscr 0x00222001, clamp set, PLL0 stopped.
- GPU-GMU-MEM arrived, 1 MiB at 0x10e4fc000.
- Reads only, so whether the hypervisor accepts writes here is still open.

Phone run, 2026-12-27, `sweetgmu=1`: `stage 2 done at 2.1`, iOS kept running.

- The hypervisor accepts SMMU writes from EL1: streams 4 and 5 (SMR0, SMR1) and
  context bank 4 read back as written, no fault latched.
- All six GMU regions are mapped; the tables fill their 0x6000 bytes exactly.
- The GMU itself has not used the mapping yet.

Phone run, 2026-12-27, `sweetgmu=2`: `stage 2 done at 2.2`, iOS kept running.

- RSCC and PDC accept writes; the sequencer code and TCS commands read back.
- Two known exceptions, the same as on the Pixel: the three HIDDEN_TCS_CMDn_ADDR
  registers keep the boot firmware's values, and the message id's low byte
  reads 0 (0x10100 for 0x10108). Both are accepted.
- PDC enabled (0x80000001). Nothing has triggered the sequences yet.

Phone run, 2026-12-27, `sweetgmu=3`: `stage 2 done at 2.3`, iOS kept running.

- a619_gmu.bin runs on the GMU: all 8192 words read back, init result
  0xbabeface after 56 us, no SMMU fault.
- CM3_CFG, SYS_BUS_CONFIG, ICACHE_CONFIG and DCACHE_CONFIG do not read back as
  written, as on the Pixel; the firmware starts anyway.
- GX is still off (SPTPRAC 0xd4).

Phone run, 2026-12-27, `sweetgmu=4`: `stage 2 done at 2.4`, iOS kept running.

- The GMU acked OOB boot_slumber and GX is on: gx_gdscr 0xf8222000, SPTPRAC
  0x28, no SMMU fault.
- Clock counter: cx_gmu 200001 kHz (so the counter is trusted), gx_cxo
  19200 kHz, gx_gfx3d and cx_gfx3d 9600 kHz. PLL0 has L 0, so this is not yet
  the 253 MHz level; that is set at step 6. gx_gmu is not running.

Phone run, 2026-12-27, `sweetgmu=5`: `stage 2 done at 2.5`, iOS kept running.

- HFI is up and all five messages (INIT, FW_VER, PERF_TBL, BW_TBL, TEST) are
  acked with error 0; the acks match the Pixel's word for word.
- The running firmware reports 0x10110000 = 1.17.
- No SMMU fault. gx_gfx3d still at 9600 kHz (measured before HFI).

Phone run, 2026-12-27, `sweetgmu=6`: `stage 2 done at 2.6`, iOS kept running.
Stage 2 is complete.

- OOB_GPU and OOB_DCVS acked, DCVS_RETURN 0. PLL0 L 0x1a; measured gx_gfx3d
  253002 kHz, cx_gfx3d 253000 kHz, cx_gmu 200001 kHz.
- First GX reads: RBBM_STATUS 0x1, no interrupts, GBIF not halted. The CP
  always-on counter advances with the GMU counter (+22030 and +22025).
- 60 s monitor: firmware alive, GX on, no SMMU fault.
- Next is stage 3: SMMU bank 0 and stream 0 for the GPU itself (the Pixel's
  patch 0106).

## Stage 3 (patch 0097, works on the phone)

`sweetgpu=4 sweetgmu=6`: all of stage 2, then the GPU's own SMMU bank, from the
Pixel's patch 0106.

- One level-1 table in GPU-GMU-MEM at +0x89000 maps 0x80000000..0x17fffffff
  1:1 in 1 GiB blocks (non-cacheable, read/write). That is this phone's 4 GiB
  of DRAM; the Pixel's range ends at 0x1ffffffff.
- Stream 0 goes to bank 0 (kgsl's GPU bank) with a 36-bit input range. The GMU
  keeps bank 4. Every write is read back; a mismatch undoes the stream match.
- Then the fault registers, RBBM_STATUS3 (stalled on a fault) and a 30 s monitor.
- The blocks also cover memory reserved for secure firmware. The GPU sends no
  traffic in this stage; later stages must only give it our own buffers.
- Pass: readback as written, no fault on either bank, not stalled, iOS stable.
  The first real table walk is stage 4's first CP fetch.

Host test: levels 1 to 3 as before; level 4 passes with a model check of the
table; a refused stream match, a busy bank, a bank fault and a stalled GPU each
stop it. The model says nothing about the hypervisor.

Phone run, 2026-12-27: `stage 3 done`, iOS kept running.

- Stream 0 (SMR2) and bank 0 read back as written, so the hypervisor lets EL1
  program the GPU's own bank: SCTLR 0x1027, TCR 0x0080201c, table at
  0x10e585000.
- No fault on bank 0 or bank 4 for 30 s, RBBM_STATUS3 0, GMU alive.
- Not tested yet: a real table walk by the GPU.

## Stage 4 (patch 0098; passed on the phone)

`sweetgpu=5 sweetgmu=6 sweetcp=N`: stages 0 to 3, then the command processor
(new `sweet_cp.c`, from the Pixel's patches 0107 and 0108). `sweetcp=N` stops
after step 4.N:

| Step | What | First of its kind |
|---|---|---|
| 4.0 | reads the registers; SQE copy, 16 KiB ring and a tripwire page in GPU-GMU-MEM | |
| 4.1 | hardware init list, each register read back | writes to the GPU block |
| 4.2 | SQE and ring registers, CP stopped | |
| 4.3 | `CP_SQE_CNTL = 1` on an empty ring | GPU reads memory through bank 0 |
| 4.4 | `CP_ME_INIT` | GPU runs a packet |
| 4.5 | markers to CP_SCRATCH_REG(7), 2.5 laps of the ring | |
| 4.6 | a marker every 10 s for 30 s | |

- Values that differ from the Pixel come from Samsung's a619 entry and
  a6xx_start: PC_DBG_ECO_CNTL 0x18000, hang detect 0x403fffff, UCHE_CLIENT_PF 1.
  UBWC mode 2 and highest bank bit 14 are the same.
- The GPU stays in secure mode and writes nothing to DRAM. No clock gating,
  CP_PROTECT or interrupts yet.
- On a failure from 4.3 on, the SQE is halted.
- Planned boots, as on the Pixel: `sweetcp=2`, then 4, then 6.

Host test: each `sweetcp` stops where it should; a model CP checks the
microcode, ring and packets; 19 injected failures each stop at their step.

Phone, 2026-12-27, `sweetcp=2`: stage 4 done at 4.2, no CP or SMMU fault, iOS
kept running. Every required 4.1 row and all 4.2 registers read back. Five
logged rows differ, the same ones with the same values as on the Pixel:
RBBM_GBIF_HALT and RBBM_NC_MODE_CNTL (0xdeafbead), RBBM_PERFCTR_GPU_BUSY_MASKED
(0x002f7fff), UCHE_GMEM_RANGE_MAX_LO (0x0017f000), CP_ROQ_THRESHOLDS_2 (0).
SECVID_TRUST_CNTL is 1 (secure mode). SQE word 0x197. PC_DBG_ECO_CNTL was
0x00180000 at reset, before we wrote Samsung's 0x00018000; check this first if
drawing misbehaves later.

Phone, 2026-12-27, `sweetcp=4`: stage 4 done at 4.4. With the SQE started on an
empty ring the GPU stays idle at 1 ms, 100 ms and 1 s with no CP fault and no
SMMU fault on bank 0 or 4, so the microcode fetch through bank 0 worked.
CP_ME_INIT was consumed: RPTR 9, idle after 10 us, as on the Pixel.

Phone, 2026-12-27, `sweetcp=6`: **stage 4 passed.** The first marker and all 80
batches of 64 landed (logged batches idle within 10 us), two ring wraps, last
value 0x5ee723ff, RPTR = WPTR 2059, tripwire page unchanged. Hold: markers
0x5ee72001..3 at 10, 20 and 30 s, no CP, CP_PROTECT or SMMU fault.

## Stage 5 (patch 0099; passed on the phone)

`sweetgpu=6 sweetgmu=6 sweetcp=5 sweetzap=N`: stages 0 to 4 (through 4.5), then
the zap shader (new `sweet_zap.c`, from the Pixel's patches 0109 and 0110).
TrustZone checks Samsung's signature on a615_zap; we only ask it to load the
file, as Android does. `sweetzap=N` stops after step 5.N:

| Step | What |
|---|---|
| 5.0 | read-only secure monitor queries, file checks, metadata copy |
| 5.1 | one GPU write to our scratch page while still in secure mode, logged only |
| 5.2 | PAS_INIT_IMAGE (signature), PAS_MEM_SETUP |
| 5.3 | zap code into its memory, PAS_AUTH_AND_RESET |
| 5.4 | CP_SET_SECURE_MODE 0 |
| 5.5 | GPU writes to the scratch page, checked by the CPU |
| 5.6 | a write and a marker every 10 s for 30 s |

- Zap memory: the live FDT's gpu_region@8b715400 is not page aligned and
  nothing refers to it. Mainline had the same address for this chip and replaced
  it as wrong (commit 44bcded2be, "sm6350: Fix ZAP region") with 0xf0d00000,
  size 0x1000. We use that: plain DRAM on this phone (TWRP's /proc/iomem), below
  XNU's RAM (0x10c000000). The image is relocatable, so TrustZone is told the address.
- RBBM_SECVID_TRUST_CNTL is never written. After 5.2 the metadata and after 5.3
  the zap memory belong to TrustZone and are not touched again.
- PAS_IS_SUPPORTED is logged only (it read 0 for everything on the Pixel).
- Planned boots, as on the Pixel: `sweetzap=0`, then 3, then 6.

Host test: each `sweetzap` stops where it should; a model TrustZone checks call
order, arguments, metadata and code, and makes later access fatal; 10 new
injected failures stop at their step, and a dropped secure write is accepted.

Phone, 2026-12-27, `sweetzap=0`: stage 5 done at 5.0. The secure monitor answers
our kernel: PAS_INIT_IMAGE, MEM_SETUP and AUTH_AND_RESET are available.
PAS_IS_SUPPORTED reads 0 for 13, 1, 4, 9 and 18, as on the Pixel. 0xf0d00000 maps
and reads without a fault (0xffffffff, 0xfffeffff; 5.3 will prove it holds data).
Metadata copy at 0x10e597000, 0 words differ.

Phone, 2026-12-27, `sweetzap=3`: **TrustZone accepted the zap**, done at 5.3.
PAS_INIT_IMAGE 0 after 13 interrupted resumes (102 ms; 17 ms on the Pixel),
PAS_MEM_SETUP(0xf0d00000, 0x1000) 0, 496 words written with 0 differing,
PAS_AUTH_AND_RESET 0 in 2.5 ms. No fault, iOS kept running. The 5.1 write landed
in secure mode, as on the Pixel, so 5.5's write alone will not prove that 5.4
left secure mode; that SET_SECURE_MODE does not hang the CP will.

Phone, 2026-12-27, `sweetzap=6`: **stage 5 passed.** CP_SET_SECURE_MODE 0 did not
hang the CP (RPTR = WPTR 2069). The GPU's 18 DRAM writes landed within 10 us per
submission with 0 of 1024 words wrong, and the 30 s hold was clean: no CP,
CP_PROTECT or SMMU fault. The same results as the Pixel's G5c.

## Stage 6 (patches 0100 and 0101; not yet run on the phone)

`sweetgpu=7 sweetgmu=6 sweetcp=5 sweetzap=5 sweetsvc=N`: stages 0 to 5 (through
5.5), then the kernel GPU service (new `sweet_gsvc.c`, from the Pixel's patches
0111 and 0111b). It needs `sweetzap` 5 or 6. `sweetsvc=N` stops after step 6.N:

| Step | What |
|---|---|
| 6.0 | register reads, fence page, IB pool, window page tables, two test buffers |
| 6.1 | CP_PROTECT table, interrupt mask, hang-detect count |
| 6.2 | fences (CACHE_FLUSH_TS), the poller thread |
| 6.3 | indirect buffers; a 64 MiB GPU address window at 8 GiB, remap with TLBIALL |
| 6.4 | 64x64 clear and copy through the service's C API |
| 6.5 | the CP waits on purpose: software and hardware hang detection, then release |
| 6.6 | 430 MHz, then 565 MHz, a self-test at each |
| 6.7 | "service ready", the self-test every 10 s for 60 s, SweetGPU published |

Different from the Pixel:

- RBBM_INTERFACE_HANG_INT_CNTL 0x403fffff, not 0x401fffff: mainline's a619 branch
  and Samsung's hang_detect_cycles agree on 0x3fffff.
- Chip id 0x06010900; start clock 253 MHz; the clock steps are perf 3 and 4 of this
  phone's table (430 and 565 MHz). The step to 565 MHz may be refused; 430 may not.
- CP_PROTECT is the same a630_protect table; mainline uses it for a619 too.
- GPU interrupt SPI 300, as on the Pixel. It stays disabled at the GIC; we poll.

Patch 0101 is the user client (`SweetGPU.cpp`, the Pixel's 0112 with its fixes b, c
and d): buffers, IOSurface import, submit, wait, info, report. It appears only after
6.7 passed. **Debug interface:** only root can open it, because whoever can submit
can read and write all memory through the GPU. `tools/sweetgpu/sweetgpu-test.c` is
its test program; nothing installs it yet.

Planned boots, as on the Pixel: `sweetsvc=1`, then 3, 5, 7.

Host test (`gpu_test.c`; patch 0100 only): every `sweetsvc` stops where it should.
The model runs the ring and indirect buffers packet by packet, walks the window's
page tables with a TLB that only TLBIALL clears, keeps CPU cache and DRAM apart for
the test buffers, enforces CP_PROTECT and runs the poller on simulated time. 14 new
injected failures: 13 stop at their step, a refused 565 MHz is accepted. Patch 0101
has not been compiled here; the kernel build will be its first check.

Phone, 2026-12-27, `sweetsvc=1`: stage 6 done at 6.1. All 32 CP_PROTECT entries,
CP_PROTECT_CNTL 0xb, the hang-detect count 0x403fffff and the interrupt mask
0x03d0e242 read back as written; the marker after them landed. Level-1 entry 8 was
free, INTID 332 disabled. No CP or SMMU fault, iOS kept running. The owner chose to
go straight to `sweetsvc=7` next instead of 3 and 5.

Phone, 2026-12-27, `sweetsvc=7`: **stage 6 done at 6.7**, the user client is registered.
Fences, indirect buffers and the window work; the buffer self-tests had no bad pixel.
The hang detectors fired as intended (hardware after 265 ms, software after 2001 ms).
430 MHz measured 430.002 MHz. No CP or SMMU fault, iOS kept running.

## Stage 7: the iOS interface on the GPU (works, being fixed up)

CoreAnimation in backboardd falls back from Metal to OpenGL ES. `libsweeteagl.dylib`
(Mesa's freedreno plus an EAGLContext stand-in, `tools/sweetgl`) serves that through
the SweetGPU user client. All of it comes from `frokfrdk/ios-sweet`, branch `sunfish`
(MIT), where it works on a Pixel 4a.

- 0102 (Pixel 0092 and 0114): `sweetenv=name:VAR=VAL` adds an environment variable to
  one program, the AMFI answers dyld needs to honour it, and an `IOAcceleratorES`
  stand-in (`sweetaccel=1`). The AMFI state answer also affects installd.
- 0103 (Pixel 0117, 0118, 0121 and the wait from 0119): a 512 MiB window, 4096 buffers
  of up to 32 MiB, `sweetgpuuser=<name>` lets one named program in besides root,
  `sweetgpupause`, `sweetsvchold`. Ours: a shortened pause also skips the 60 s and 30 s
  monitors, so the service is up about 4 s after the probe starts (simulated).
- 0104 (Pixel 0119 and 0120, rewritten for our framebuffer, which has no MDP scaler):
  wait for the GPU and drop stale CPU cache lines before copying a frame, and hold the
  next swap until the previous frame is copied. Off with `sweetfb_gpusync=0` and
  `sweetfb_swapwait=0`; does nothing until the GPU service is up.

**Security:** with `sweetgpuuser=backboardd`, backboardd can reach all memory through the
GPU. A process name is not an identity check. For experiments only.

Boot arguments planned for the phone, on top of stage 6's:
`sweetgpudelay=10 sweetgpupause=100 sweetsvchold=0 sweetgpuuser=backboardd sweetaccel=1
sweetenv=backboardd:DYLD_INSERT_LIBRARIES=/usr/lib/libsweeteagl.dylib`

The library has to be put in /usr/lib of the iOS root (`tools/sweetgpu-root.py`). Without
the boot arguments nothing loads it, so an older boot image undoes this stage.

Host tests: `gpu_test.c` passes as before with the larger window, whose page tables now
sit in XNU memory. sweetdrm's own test passes on Linux with the 619 ids (address and
undefined-behaviour checks on). 0102, 0104, SweetGPU.cpp and the libraries have only
been checked to apply, not compiled.

**First boot, 2026-12-27: failed, only console text.** Stages 0 to 6 passed, the library
loaded in backboardd, opened SweetGPU and created its context ("FD619"). CoreAnimation
then made its screen surfaces in the 10-bit format `b3a8`, which the library refuses, so
the framebuffer was incomplete and backboardd crashed in a loop. No GPU work was sent.

Cause, read from the 16.7.16 QuartzCore and libMobileGestalt: `CADeviceUseCIF10` takes
MobileGestalt's `HasExtendedColorDisplay`, which is true when `/product`
`artwork-display-gamut` is `P3`. That is the iPhone X's value, copied by mkadt.py.
mkadt.py now writes `sRGB`, which should keep the surfaces BGRA. A boot-image-only change:
the kernel, the library and the command line stay the same. See the second boot.

**Second boot, 2026-12-27: failed later.** The sRGB change works: the 1125x2436 screen
surface is BGRA (0x42475241), the library attaches it and the first draw is prepared.
Then backboardd crashes in `IOSurfaceClientGetBulkAttachments`, still with no GPU submit.

Cause: IOSurface selector 6 (wrap client image) was answered with success and zeros, so
the surface had no state page. frokfrdk/ios-sweet already fixed this in its own version
of patch 0046. `0105-m23xq-surface-client-memory.patch` brings those changes over: it
refuses selectors 6 and 7, honours `IOSurfaceAddress`, aligns rows to 64 bytes and pads
to 4 rows. It applies cleanly; not compiled or run yet. All other patches the two
projects share are identical.

**Third boot, 2026-12-27 (with 0105): the GPU draws the iOS home screen.** No backboardd
crash; 321 GPU submits in the busiest logged 5 s. Text, dock and layers look right. Two
faults seen by the owner:

- App icons are sheared. They are 180x180 client-memory images; the surface stride is 768
  and rowfix in tools/sweetgl assumes 736. The log does not show the real row spacing.
  `0106-m23xq-surface-client-rows.patch` copies such images row by row to the spacing
  rowfix reads, and logs the spacing the caller asked for. The row calculation is checked
  on the host; the patch is not compiled or run yet. A copied image does not follow later
  changes to the caller's memory.
- Slight stutter: at most 103 frames in 5 s (about 21 a second), with `sweetfb_hz=30`.
  The next image uses `sweetfb_hz=60`.

The two home screen widgets show only "Waiting...", cause not looked into.

**Fourth boot, 2026-12-28 (with 0106, `sweetfb_hz=60`): icons are right, then the GPU
stalled.** The log confirms the icon cause: 180x180 images come with 720-byte rows, now
copied to 736. Scrolling was only slightly faster (owner's impression).

While Settings was scrolled, the poller saw no progress for 2 s (fence 2440 of 2444) and
stopped the service for good; backboardd then crashed on every start and the screen stayed
white. No SMMU fault, no CP error. RBBM_STATUS 0x00e51df5: shader and render blocks busy.
RPTR was 3308 at the verdict and 3323 (= WPTR) in the dump after the SQE was halted. So the
GPU may have been slow rather than stuck; the cause is not known. Voltage for 565 MHz
and the start-up registers match the vendor sources. The kernel does not vote for memory
bandwidth for the GPU, which may slow it down; not measured.

`0107-m23xq-gpu-stall-watch.patch` watches for 10 s and logs the state each second. The
host test covers a stall that ends (fault 49) and a real hang (43). It does not fix a real
hang. The next image also turns off two library diagnostics (`SWEETEAGL_STRIPE=0`,
`SWEETEAGL_TEXCHECK=0`), which read images back and log draws during scrolling.

**Fifth image, 2026-12-28 (with 0107, diagnostics off), two boots:** the owner saw the white
screen in one and not in the other. Only the last boot's log survives, since every boot
writes the log from the start again; that one is the good run (at least 120 s after
backboardd started, no stall). So the stall state is still not captured. In the good run
backboardd used 5.1 to 6.1 s of CPU time per 5 s while scrolling and showed at most about
19 frames a second in those periods, with an average GPU wait under 2 ms per frame: the CPU
side limits the speed, not the GPU.

**Third boot of the same image:** no white screen, no stall in the log, again about 19 frames
a second at most while scrolling with backboardd using a whole core.

`0108-m23xq-cpufreq.patch` sets the CPU clock, which nothing did before. Register layout and
addresses agree between the Pixel port, Samsung's drivers and the M23 device tree. The
M23's Linux lists 300 to 1804.8 MHz for CPUs 0-5 and up to 2208 MHz for CPUs 6-7 (not used
by iOS yet). Boot argument `sweetcpumhz=1517` asks for 1516.8 MHz and L3 940.8 MHz (the
vendor's pairing). The clock the bootloader leaves is not known yet; the log will show it.
`shim/m23xq/test/cpufreq_test.c` covers the choices on fake registers. Not built by the
workflow or run on the phone yet. Heat: only the hardware limiter protects the cores here.

**Phone, `m23-gpu7f-boot.img` (0108, sweetcpumhz=1517):** no stall, no white screen. The
clock was not the cause of the slow scrolling: the bootloader already leaves CPUs 0-5 at
1516.8 MHz (counted 1516 MHz) and L3 at 1209.6 MHz, so the driver changed nothing. CPUs 6-7
are not started (enable reads 0x2, row 0).

While scrolling: at most 83 presents in 5 s (about 17 a second) with backboardd using 5.4 s
of CPU in 5 s. Per frame that is about 105 draw calls and 17 submits. Of the 5 s, GL calls
take 4.2 s (draws 3.0 s, submits 1.1 s including 0.7 s of cache cleaning); waiting for the
GPU is near zero. The GPU is not the limit, one small core is. Options: the top small level
(1804.8 MHz, +19 % clock); CPUs 6-7, which Linux rates 1024 against 452 per core, with
backboardd kept on them (the Pixel port runs all 8 but treats them as equal); fewer or
cheaper submits.

`0109-m23xq-big-cores.patch`: with `cpus=8 sweetbig=1767` CPUs 6-7 are started, asked for
1766.4 MHz, and preferred for threads that submit GPU work (log: `SWEET BIG`, with the share
of submits made on them). Other threads may still use them. Starting them on the M23 is
untested; the Pixel port does it on its A76 cores. The A77's erratum 1508412 (deadlock) also
needs a firmware half, which is not checked here; the core revision is not known either.
Tests: `shim/m23xq/test/cpufreq_test.c`, `bigcore_test.c`. Kernel not built yet.

**Phone, `m23-gpu7g-boot.img` (0109, cpus=8 sweetbig=1767):** all 8 cores run, CPUs 6-7 count
1766 MHz, 7852 of the first 8000 submits were made on them. No white screen, no stall. At most
218 presents in 5 s (about 44 a second) against 83 before. The user reports smoother scrolling
with slight hitches left, and **no clock on the lock screen** (not known whether earlier GPU
images showed it).

CoreAnimation's GL renderer has no program for some passes, so they draw nothing: offscreen
passes such as one of 763x413 read back fully transparent with program 0. That may be the
clock; it is not proven. The library now draws small filter passes (shader ids 26-45, at most
half the panel) as plain copies, without the filter's effect, and logs the others it skips. Its
diagnostics (framebuffer read-back, glGetError after every call and three more) are off by
default: 89 read-backs ran in this boot, each waiting for the GPU. Library not built yet.

**Phone, new library and `m23-gpu7h-boot.img` (sweetbig=2208):** the user reports the lock
screen clock is back and scrolling is smooth. The 763x413 pass is shader id 45, now drawn as a
plain copy. CPUs 6-7 count 2208 MHz with L3 at 1459 MHz; 98 % of 20000 submits ran on them. At
most 250 presents in 5 s (50 a second, 44 before). No GPU stall. Still not drawn: full-screen
passes with ids 20, 45, 61 and 66 and one 765x415 pass with id 20. Preferences crashed once
(signal 5), cause not known.

## Missing effects: vibrancy, colour matrix, home bar

With the library of image 7h the log names
these passes CA's GL renderer has no shader for:

| id | what it is | now |
|---|---|---|
| 45 | vibrancy: what is under the element, through a 4x5 colour matrix, with the element's alpha as mask | drawn; so far small ones were a plain copy and full-screen ones were missing |
| 20 | colour matrix on a premultiplied source | drawn |
| 53 | home bar: source brightness through a colour map, then an overlay on itself | drawn |
| 61 | last brightness correction of the screen | left out on purpose |
| 66 | noise against banding | left out on purpose |

`tools/sweetgl/eagl/sweeteagl_effects.h` has the shaders and gets their values:
CA hands them to `GLContext::function_uniform`, which drops them when there is
no program, so that one object gets a vtable copy whose entry also keeps them.
The object also tells which function a draw is for; the last shader key could
be an earlier one, so ids in older logs are not certain. It is adopted only if
its fields and that entry match the iOS 16.7.16 QuartzCore, otherwise the plain
copy stays. `SWEETEAGL_EFFECTS=0` turns all of it off.

Checked on the computer: `test/effects_test.c` (keeping the values, a destroyed
and reused object) and `test/effects_test.py`, which runs the three shaders on
llvmpipe and compares each pixel with the same arithmetic. The offsets come
from reading the disassembly and are first tried on the phone. In the log look
for `7.7 effects:` and `7.7 effect id`.

**Phone, this library and `m23-gpu7i-boot.img`:** the user reports it runs very well, but the
lock screen clock is slightly wrong again. All three programs link and draw without GL errors.
At most 234 presents in 5 s; no white screen.

Two differences from iOS found since. Id 28 (`capture_backdrop`, `downsample_8` in iOS) copies
what is behind an element at less than a quarter of its size as the mean of 16 points; it was a
plain copy, one point each, so vibrancy had a grainy background to work on. It is now drawn that
way. Vibrancy also limits its colour to full brightness before the mask, as iOS's software
renderer does (its Metal shader does not). 
The user then said the digits are cut off, which neither explains. A likelier cause: our draws
placed elements with the last matrix CA uploaded for that framebuffer, but CA uploads it only to
programs it has, so it could be another element's. We now take the one its context holds for the
draw (+0x7d0, after the transform at +0x2f8 if set), as its `update_shader` does. The log says when
the two differ.

**Phone, 2026-12-28, that library:** the clock is whole, the user confirms. The log shows the two
matrices did differ for the clock's passes (e.g. id 20: offset -1.47 -2.26, last uploaded
-1.06 -1.31).

## Towards a steady 60 frames a second

That run reached 286 presents in 5 s (57 a second) while scrolling, 232 and 255 in the periods
before it. The GPU is waited for 2 ms a frame. backboardd used 4.9 s of CPU in 5 s, of which GL
calls 3.6 s: the CPU is the limit. Changes:

- `GALLIUM_THREAD=1` (Mesa's normal setting; the port had it off): Mesa's driver half runs on its
  own thread, so drawing can use both fast cores. A `glFlush` still waits for that thread, so a swap
  comes after its frame's submit, as before. Undo without a new library:
  `sweetenv=...;backboardd:GALLIUM_THREAD=0`.
- `mesa/0006`: Mesa blocks SIGBUS in its threads, but sweetdrm's write tracking works by it, so the
  first write from the new thread would have killed backboardd. Also raises that thread's priority.
- Write tracking took 14687 faults in those 5 s. A page that faulted now stays writable for 8
  cleans.
- The debugging copies and compares of 4 MiB blocks are off (`SWEETDRM_SAMPLE=1` turns them on).

**Phone, 2026-12-28, that library:** the user reports it runs really nicely. No stall apart from the
deliberate self-test, backboardd did not crash. The busiest period had 266 presents in 5 s (53 a
second), so a steady 60 is not shown. The caller's GL time per present fell from 12.7 to 7.1 ms and
backboardd's CPU time from 17.2 to 13.3 ms, comparing the busiest period of each run (not the same
scrolling, so a rough comparison).

## Apps without Metal (same run)

- **Settings crash** (some pages): a call to address 0 in CoreImage `CI::GLContext::init`, from
  MobileIcons' `_MI_sharedIconCompositorContext`: with no Metal device CoreImage asks for an
  OpenGL ES context, and only backboardd has our library. A Metal device for apps should avoid it.
- **Photos is black**: it starts and does not crash. ios-sweet-gpu's notes blame the missing
  sandbox extension for `kTCCServicePhotos` (our stand-in answers op 5 and 6 with ENOENT); this log
  has `SWEET Sandbox: tccd op 5` too. Their patch 0176 issues the tokens. Not confirmed here.
- **Phone is black**: it starts and does not crash. Cause unknown.

## Metal: what exists

ios-sweet-gpu (MIT) has a working but partial Metal driver, RedwoodMetal, for the Adreno 618, on the
same iOS build: 15 of 19 of its own tests pass. Drawing the whole interface with it is slow and has
faults. Its boot-arg `sweetmetal_procs=` offers the device only to named processes, so apps could use
Metal while backboardd keeps our OpenGL. To do: its kernel interface (0082, 0083 and later) against
our SweetGPU service, the Adreno 619's settings, and a build on GitHub.

**Step 1:** `tools/sweetmetal` puts our `sweetdrm` under the
driver in place of its own kernel layer, so its kernel patches are not needed. Patch 0112 publishes
the plug-in (`sweetmetal=1`) and lets the processes in `sweetmetal_procs=` open SweetGPU. First only
`metaltest`, a program that draws off screen and logs PASS or FAIL per feature; apps after that.

Open points:

- All clients share one GPU address space and one ring, so a bad app can stall the GPU for the
  whole interface.
- The driver was written for write-combined buffers. Ours are cached: a buffer the GPU wrote and
  the CPU reads through a pointer it kept may show old data. The self-test's buffer tests tell.
- `CAMetalLayer` (games, Camera) uses the donor's own surface requests in `redwooddrawable.m`,
  which are not connected.
- IOSurfaces whose rows we repack (patch 0106) are not handled here.

**First try on the phone: no interface.** backboardd crashed on every start, so nothing was drawn.
It is not in `sweetmetal_procs`, and the plug-in refused it by releasing a device it had not
initialised; iOS 16.7.16's `-[_MTLDevice dealloc]` then calls `dispatch_release(NULL)`. Fixed in
`driver-patches/0100`: refuse without the release. `_MTLRegisterDevices` skips a nil device (checked
in its code). `metaltest` was killed at the default daemon memory limit while the driver opened, before
its first result; it now raises its limit to 1024 MB. Without `sweetmetal=1` neither can happen.

**Photos:** patch 0111 answers sandbox extension issue and consume (`sweetsbext=0` turns it off).

## Backlight

With the display off the LCD kept glowing: `SweetFramebuffer.cpp` only blacked out the panel
memory. The light comes from a Kinetic KTZ8864B (I2C address 0x11, SE8, gpio19 and gpio20; this
phone's device tree and Samsung's NT36672C_TL066FVMC02 panel code, which switches it off with
register 0x08 = 0). `0110-m23xq-backlight.patch` (`sweetbl=1`, new `sweet_backlight.c`) dims it
over 12 vsyncs and switches it off and on. It writes only registers 0x05 and 0x08, never the
panel's bias voltages, and nothing at all unless the chip answers and is lit as the bootloader
leaves it. The old fade rewrote the panel memory on each vsync, a likely cause of the stutter
when locking; not measured. The panel itself stays powered. Test:
`shim/m23xq/test/backlight_test.c`. 

**Phone, `m23-gpu7i-boot.img`:** the chip answers as expected (config 0x6b, brightness 0xc2,
enable 0x13). Each time the display went off and on the light was switched with it and read back
as 0x13. The user reports no problem with it.

## Arcturus on the phone

**Phone, 2026-12-28, Arcturus (run 52311918965) and `m23-gpu8a-boot.img`:** iOS starts; backboardd,
SpringBoard and the apps are refused a device without crashing. `metaltest`: 27 passed, 1 failed, 5 skipped
(they ask for ios-sweet-gpu's own boot-arg), no GPU stall apart from the deliberate self-test. The failure is
test 20: Arcturus takes a scissor rectangle of width 0 as the whole target instead of drawing nothing.

The user reports Photos now opens (patch 0111, the sandbox tokens; it had no Metal device in this run). Missing:
the bottom bar icons in Photos and Phone and the iCloud sign-in icon in Settings. Cause unknown. Phone makes two
LA08 surfaces, Photos none, so that format does not explain both. Next: `m23-gpu8b-boot.img`, the same kernel
with `sweetmetal_procs=Preferences,MobileSlideShow,MobilePhone`.

## Missing icons: A B G R images

**Phone, 2026-12-28, `m23-gpu8b-boot.img`:** the icons are still missing. Only Photos opened Metal and it submitted
nothing, so they do not depend on it. The missing ones (Photos' four tab bar icons, the 180x179 sign-in picture, the back
chevron) are the surfaces CA binds with `attachImage`. It does that when its GL renderer has no enums for the image's
format; at 4 bytes a pixel that is CA format 0xf, bytes A B G R (`attach_surface_texture`, `image_parameters` and
`coregraphics_image_format` in QuartzCore). The library read them as BGRA, so black icons had alpha 0, and at the wrong row
spacing. It now copies them and swizzles. Not built or run yet.

Phone (blank) and Settings > General > About (does not open; Settings is blank when opened again) neither crash nor ask for
Metal. Cause unknown. `m23-gpu8c-boot.img` has `sweetsample=MobilePhone,Preferences`: their thread stacks go to the log
90, 210 and 330 s after boot. Only Preferences may use Metal there.

## Memory speed (patch 0113)

The GPU already runs at 565 MHz (measured at start), but nothing in the port voted for DRAM or
system cache bandwidth. `0113-m23xq-memory-speed.patch` votes the maximum on MC0, SH0 and ACV through
RPMh, once at start; Linux's drivers for this SoC use the same names, command format and limits. The
idea and values come from ios-sweet (DanaTheScripterAlt 0169, from HackiOS, MIT). `sweetddr=0` turns
it off. The log line `SWEET DDR:` has one core's read speed before and after.

Whether this is what makes frames late is not proven: the owner found the run with Metal for three
apps slightly less smooth, and its log has 26 late GPU waits against 1 in an earlier run, with
different scrolling. The memory stays at full speed all the time, so the phone may get warmer
and use more battery. Test: `shim/m23xq/test/ddr_test.c` (7 cases pass). Not built or run on the phone yet.

The black Phone app is probably the case in NOTES.md: its main thread waits for voicemail, which needs
the modem. Not confirmed here; `m23-gpu8c-boot.img` would show it.

## Frames shown in place (patch 0114)

Every frame was copied by the CPU from backboardd's surface (1125x2436) into the boot framebuffer.
`0114-m23xq-scanout.patch` points the display pipe at the surface itself. The idea is veux's zero-copy
present and the Pixel 3 port's 0145 (MIT). Differences here: no scaler (we show the frame 1:1, cropped),
any of the four pipes, and only 8 buffers of 16 MiB from 0xe0000000, because our backboardd keeps two frames.

- `sweetscan=0` (default) off, `1` logs the display and SMMU registers, `2` uses it. Unexpected registers,
  a translated display stream or a flip that does not take: frames are copied as before.
- backboardd draws into two surfaces in turn, so a swap returns only when the display has left the other one.
  A frame that misses the 16.7 ms deadline therefore waits for the next one: this may cost frames when drawing
  is slow. Compare `SWEET FBSYNC` and `SWEET SCAN` with and without it.
- `SWEET SCAN` also logs how long the copy takes; that was never measured.
- The buffers are outside XNU's RAM, where `flush_dcache64` by physical address panics, so SweetGPU skips them.

Test: `shim/m23xq/test/scanout_test.c`. Not built or run on the phone yet: which pipe the bootloader
uses, and whether the display can read 0xe0000000, are unknown until then.

## Reinstall (December 2026)

The first start on a fresh iOS disk stays on the Apple logo for 15 to 30 minutes: LaunchServices registers
about 170 apps, roughly 5 s each, and SpringBoard waits for it. Later starts take about 2 minutes.
