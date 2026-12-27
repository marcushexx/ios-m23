/*
 * Host test of the M23 GPU stages 0 to 6 (patches 0094 to 0100): the real sweet_rpmh.c and
 * sweet_gpu.c run on fake memory, with the firmware files given as arguments
 * SQE GMU ZAP-MDT ZAP-B02 and a made-up cmd-db. MMIO writes trap: the
 * registers and the cmd-db are mapped read-only while the thread runs.
 * Stage 1 registers are simulated: an access that would hang the bus, a write
 * outside the expected list or any access to the GPU block itself is fatal.
 * Stage 2 (level 3, argument 9 = sweetgmu) also has a model SMMU, PDC and GMU: the GMU checks the
 * firmware, tables and messages the way Samsung's driver sets them and walks the page tables itself.
 * The model follows the vendor drivers; it says nothing about the hypervisor.
 */
#include "gpu_stub/k.h"
#include <sys/mman.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <ucontext.h>
#define ARM64_BOARD_CONFIG_SWEET 1
#define SWEET_GPU_HOST_TEST 1
static uint32_t gpu_rd(vm_offset_t base, uint32_t off);
static void gpu_wr(vm_offset_t base, uint32_t off, uint32_t val);
static uint64_t smmu_rd64(vm_offset_t base, uint32_t off);
static void smmu_wr64(vm_offset_t base, uint32_t off, uint64_t val);
#include "sweet_rpmh.c"
#include "sweet_gpu.c"
#include "sweet_smmu.c"
#include "sweet_gmu.c"
#include "sweet_cp.c"
static void zap_smc(const uint64_t in[8], uint64_t out[4], uint64_t *a6);
#include "sweet_zap.c"
#include "sweet_gsvc.c"
void sweet_gpu_uc_publish(void) { printf("SIM: SweetGPUReady published\n"); }

static uint8_t *rsc, *db, *qf, *ram;
static uint64_t blob_pa[5], blob_len[5];
static uint8_t *gcc, *cc, *gmu, *cxm, *smm, *pcfg, *pseq, *gpub;
static int fault;       /* 1 GDSC never comes up, 2 cfg_ahb off at start, 3 RCG stuck, 4 CX already on,
                         * 5 SMR refused, 6 CM3 never starts, 7 OOB not acked, 8 HFI ack error, 9 gfx3d clock dead,
                         * 10 PDC write dropped, 11 SMMU fault at CM3 start, 12 wrong gfx.lvl table,
                         * 13 GPU SMR refused, 14 GPU bank fault, 15 GPU stalled, 16 bank 0 in use,
                         * 17 GBIF halt stuck, 18 address mode refused, 19 SQE fetch faults, 20 ME_INIT hangs,
                         * 21 marker lost in batch 40, 22 stray GPU write, 23 CP_HW_FAULT in the hold,
                         * 24 no SMC64, 25 INIT_IMAGE refused, 26 AUTH_AND_RESET refused, 27 EBUSY for ever,
                         * 28 SET_SECURE_MODE hangs, 29 DRAM write lost, 30 carve-out bit stuck, 31 secure write
                         * dropped (allowed), 32 stray word in the hold, 33 INTERRUPTED for ever, 34 MEM_SETUP refused,
                         * 35 CP_PROTECT write refused, 36 first fence lost, 37 TLBIALL without effect, 38 TLBSTATUS stuck,
                         * 39 one copied pixel wrong, 40 the CP does not resume, 41 565 MHz refused (allowed), 42 430 MHz
                         * refused, 43 GPU hang in the hold, 44 CP_HW_ERROR in the hold, 45 level-1 entry 8 in use,
                         * 46 GPU interrupt enabled, 47 no hardware hang detect, 48 no contiguous memory,
                         * 49 GPU stalls 5 s in the hold, then goes on */
static int level = 1, missing = -1, badrange = -1, stop = 0, cpstop = 0, zapstop = 0, svcstop = 0;
static uint8_t *hcpu, *hram, *gic; static int perf = 1;
static uint8_t *carve; static int tz, zapped, unsecure, intr_n; static uint64_t tz_md;
#define RAM_PA 0x100000000ull
#define RAM_SZ 0x400000ull

vm_offset_t ml_io_map(vm_offset_t pa, vm_size_t len)
{
	if (pa >= 0x18220000u && pa + len <= 0x18224000u) return (vm_offset_t)rsc + (pa - 0x18220000u);
	if (pa >= 0x80860000u && pa + len <= 0x80880000u) return (vm_offset_t)db + (pa - 0x80860000u);
	if (pa == 0x786014u && len == 4) return (vm_offset_t)qf + 0x14;
	if (pa == 0x100000u && len <= 0x1f0000u) return (vm_offset_t)gcc;
	if (pa == 0x3d90000u && len == 0x9000u) return (vm_offset_t)cc;
	if (pa == 0x3d6a000u && len == 0x31000u) return (vm_offset_t)gmu;
	if (pa == 0x3d9e000u && len == 0x1000u) return (vm_offset_t)cxm;
	if (pa == 0x3d40000u && len == 0x10000u) return (vm_offset_t)smm;
	if (pa == 0xb290000u && len == 0x10000u) return (vm_offset_t)pcfg;
	if (pa == 0xb490000u && len == 0x10000u) return (vm_offset_t)pseq;
	if (pa == 0x3d00000u && (len == 0x10000u || (level >= 5 && len == 0x40000u))) return (vm_offset_t)gpub;
	if (pa == 0x17a00000u && len == 0x1000u && level >= 7) return (vm_offset_t)gic;
	if (pa == 0xf0d00000u && len == 0x1000u && level >= 6 && !tz) return (vm_offset_t)carve;
	fprintf(stderr, "UNEXPECTED MAP %#lx+%#lx\n", (long)pa, (long)len); exit(3);
}
vm_offset_t ml_io_map_wcomb(vm_offset_t pa, vm_size_t len) { if (pa >= 0x140000000ull && pa + len <= 0x140200000ull) return (vm_offset_t)hram + (pa - 0x140000000ull); /* uncached: DRAM itself */ if (pa != blob_pa[4] || len != blob_len[4]) exit(3); return (vm_offset_t)ram + (pa - RAM_PA); }
vm_offset_t ml_static_ptovirt(uint64_t pa) { return (vm_offset_t)ram + (pa - RAM_PA); }
int PE_parse_boot_argn(const char *n, void *p, int s) { const char *ev = getenv(n); /* any other boot-arg, from the environment */ if (ev && s == 4) { int v = atoi(ev); memcpy(p, &v, 4); return 1; } if (!strcmp(n, "sweetgpu")) { memcpy(p, &level, s); return 1; } if (!strcmp(n, "sweetzap")) { memcpy(p, &zapstop, s); return 1; } if (!strcmp(n, "sweetsvc")) { memcpy(p, &svcstop, s); return 1; } if (!strcmp(n, "sweetcp")) { memcpy(p, &cpstop, s); return 1; } if (!strcmp(n, "sweetgmu")) { memcpy(p, &stop, s); return 1; } return 0; }
int SecureDTLookupEntry(void *b, const char *p, DTEntry *e) { (void)b; *e = p; return kSuccess; }
int SecureDTGetProperty(DTEntry e, const char *n, void const **v, unsigned *s)
{
	static uint64_t base = RAM_PA, size = RAM_SZ; static DTMemoryMapRange r[5];
	(void)e;
	if (!strcmp(n, "dram-base")) { *v = &base; *s = 8; return kSuccess; }
	if (!strcmp(n, "dram-size")) { *v = &size; *s = 8; return kSuccess; }
	for (int i = 0; i < 5; i++) if (!strcmp(n, gpu_blob_names[i])) {
		if (i == missing) return 1;
		r[i].paddr = blob_pa[i]; r[i].length = i == badrange ? RAM_SZ * 2 : blob_len[i];
		*v = &r[i]; *s = sizeof(r[i]); return kSuccess;
	}
	return 1;
}
/* Simulated time. The first thread runs in place; the poller is a coroutine that runs whenever its deadline passes. */
static uint64_t now_ns = 1000000000ull, main_dl, poll_dl;
static ucontext_t main_cx, poll_cx; static int poll_on, in_poll;
static void (*poll_f)(void *, wait_result_t);
static void gpu_tick(void);
uint64_t sim_now(void) { return now_ns; }
static void poll_main(void) { poll_f(0, 0); poll_on = 0; }
static void run_to(uint64_t t)
{
	while (poll_on && !in_poll && poll_dl <= t) {
		if (poll_dl > now_ns) now_ns = poll_dl;
		gpu_tick(); in_poll = 1; swapcontext(&main_cx, &poll_cx); in_poll = 0;
	}
	if (t > now_ns) now_ns = t;
	gpu_tick();
}
void sim_delay(unsigned us) { if (in_poll) now_ns += us * 1000ull; else run_to(now_ns + us * 1000ull); }
void sim_deadline(uint64_t d) { if (in_poll) poll_dl = d; else main_dl = d; }
void sim_block(void) { if (in_poll) swapcontext(&poll_cx, &main_cx); else run_to(main_dl); }
int kernel_thread_start(void (*f)(void *, wait_result_t), void *a, thread_t *t)
{
	static int n;
	*t = 0;
	if (!n++) { f(a, 0); return KERN_SUCCESS; }
	static char stack[1 << 18]; getcontext(&poll_cx);
	poll_cx.uc_stack.ss_sp = stack; poll_cx.uc_stack.ss_size = sizeof(stack); poll_cx.uc_link = &main_cx;
	poll_f = f; makecontext(&poll_cx, poll_main, 0); poll_dl = now_ns; poll_on = 1; return KERN_SUCCESS;
}
static int locked;
void lck_mtx_lock(int *l) { (void)l; if (locked++) exit(5); }
void lck_mtx_unlock(int *l) { (void)l; if (--locked) exit(5); }
/* Contiguous kernel memory at HEAP_PA: what the CPU sees, what is in DRAM, and what both last agreed on */
#define HEAP_PA 0x140000000ull
#define HEAP_SZ 0x200000ull
static uint8_t *hsync; static uint8_t hused[HEAP_SZ >> 14]; static int hlive;
int kmem_alloc_contig(vm_map_t m, vm_offset_t *va, vm_size_t sz, vm_offset_t mask, ppnum_t a, ppnum_t b, int c, int d)
{
	unsigned n = sz >> 14, run = 0; (void)m; (void)mask; (void)a; (void)b; (void)c; (void)d;
	if (fault == 48 || (sz & 0x3fff)) return 3;
	for (unsigned i = 0; i < sizeof(hused); i++) {
		run = hused[i] ? 0 : run + 1;
		if (run == n) { i -= n - 1; memset(hused + i, 1, n); hlive += n; *va = (vm_offset_t)hcpu + ((uint64_t)i << 14); memset((void *)*va, 0, sz); return 0; }
	}
	return 3;
}
void kmem_free(vm_map_t m, vm_offset_t va, vm_size_t sz)
{
	uint64_t i = (va - (vm_offset_t)hcpu) >> 14; (void)m;
	for (uint64_t k = i; k < i + (sz >> 14); k++) { if (!hused[k]) exit(6); hused[k] = 0; hlive--; }
}
ppnum_t pmap_find_phys(pmap_t p, addr64_t va) { (void)p; return (ppnum_t)((HEAP_PA + (va - (addr64_t)hcpu)) >> 14); }
void flush_dcache64(addr64_t pa, unsigned n, int phys)
{
	if (!phys || pa < HEAP_PA || pa + n > HEAP_PA + HEAP_SZ || (pa & 63)) exit(7);
	for (uint64_t o = pa - HEAP_PA, e = o + n; o < e; o += 64) {
		if (memcmp(hcpu + o, hsync + o, 64)) memcpy(hram + o, hcpu + o, 64);
		memcpy(hcpu + o, hram + o, 64); memcpy(hsync + o, hram + o, 64);
	}
}
static uint8_t *pg(size_t n) { return mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
static void p16(uint32_t o, uint16_t v) { memcpy(db + o, &v, 2); }
static void p32(uint8_t *b, uint32_t o, uint32_t v) { memcpy(b + o, &v, 4); }

static uint32_t g32(uint8_t *b, uint32_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static void die(const char *w, uint32_t o) { printf("SIM FATAL: %s at %#x\n", w, o); exit(4); }
static int cfg_on(void) { return g32(gcc, 0x45004) & 1; }
static int cx_on(void) { return g32(cc, 0x1540) >> 31; }
static void check(uint8_t *b, uint32_t o)
{
	if (o & 3) die("unaligned", o);
	if (b == cc && (!cfg_on() || o >= 0x9000)) die("gpucc bus hang", o);
	if ((b == gmu || b == cxm) && (!cx_on() || !(g32(cc, 0x1098) & 1) || !(g32(cc, 0x109c) & 1) ||
	    !(g32(cc, 0x1078) & 1) || !(g32(gcc, 0x4500c) & 1))) die("GMU bus hang", o);
	if (b >= smm && b < smm + 0x10000 && !(g32(gcc, 0x4500c) & 1)) die("SMMU bus hang", o);
	if (b == cc && (o == 0x1054 || o == 0x1060 || o == 0x1064) && !(g32(cc, 0x100c) >> 31)) die("gx branch read with GX off", o);
	if (b == gpub && (!(g32(cc, 0x100c) >> 31) || fault == 9)) die("GPU block access without GX", o);
}

/* ---- model GMU ---- */
#define GR(r) ((r) * 4u - 0x6a000u)
static int cm3, gx, hfi_up, msgs, gpu_oob;
static const uint8_t *fwimg;
/* GMU virtual -> host pointer through the SMMU bank stream sid is matched to */
static uint8_t *walk(uint32_t sid, uint32_t va)
{
	for (int i = 0; i < 24; i++) if (g32(smm, 0x800 + 4 * i) == (0x80000000u | sid)) {
		uint8_t *cb = smm + 0x8000 + 0x1000 * (g32(smm, 0xc00 + 4 * i) & 0xff); uint64_t t, d;
		if (!(g32(cb, 0) & 1)) die("bank off", sid);
		if ((g32(cb, 0x30) & 0x3f) != 32) die("T0SZ", g32(cb, 0x30));
		memcpy(&t, cb + 0x20, 8); t &= 0xfffffffff000ull;
		for (int l = 30; l >= 12; l -= 9) {
			if (t < blob_pa[4] || t >= blob_pa[4] + blob_len[4]) die("walk outside GMU memory", va);
			memcpy(&d, ram + (t - RAM_PA) + 8 * ((va >> l) & (l == 30 ? 3 : 511)), 8);
			if ((d & 3) != 3) die("GMU translation fault", va);
			t = d & 0xfffffffff000ull;
		}
		if (t < blob_pa[4] || t >= blob_pa[4] + blob_len[4]) die("page outside GMU memory", va);
		return ram + (t - RAM_PA) + (va & 0xfff);
	}
	die("GMU stream not matched", sid); return 0;
}
/* the GPU's stream 0: bank 0, 36-bit input, 1 GiB blocks, DRAM 1:1 and nothing else */
static void check_idmap(void)
{
	static int said;
	uint8_t *cb = smm + 0x8000; uint64_t t, d; int hit = 0;
	for (int i = 0; i < 24; i++) if (g32(smm, 0x800 + 4 * i) == 0x80000000u) { hit++; if (g32(smm, 0xc00 + 4 * i) & 0x300ff) die("stream 0 not on bank 0", i); }
	if (hit != 1 || !(g32(cb, 0) & 1) || (g32(cb, 0x30) & 0x3f) != 28) die("GPU bank", hit);
	memcpy(&t, cb + 0x20, 8); t &= 0xfffffffff000ull;
	if (t < blob_pa[4] + 0x89000 || t + 0x1000 > blob_pa[4] + blob_len[4]) die("GPU table place", 0);
	for (uint64_t i = 0; i < 64; i++) {
		memcpy(&d, ram + (t - RAM_PA) + 8 * i, 8);
		if (i == 8 && level >= 7) { if (d && (svcstop < 3 || (d & 3) != 3) && fault != 45) die("window entry", (uint32_t)d); continue; }
		if (i >= 2 && i < 6 ? (d & 0xffffc0000000ull) != i << 30 || (d & 3) != 1 || !(d & 1 << 10) || (d & 1 << 7) : d != 0) die("1:1 entry", (uint32_t)i);
	}
	if (!said++) printf("SIM: stream 0 walks to DRAM 1:1\n");
}
/* ---- model CP: runs the ring the way the SQE does for the packets stage 4 sends ---- */
static int sqe_on, me_init, marks;
static uint32_t gr(uint32_t r) { return g32(gpub, r * 4); }
/* GPU physical = virtual through stream 0; reads only inside our memory */
static uint8_t *gpu_mem(uint64_t a) { check_idmap(); if (a < blob_pa[4] + 0x8a000 || a >= blob_pa[4] + blob_len[4]) die("GPU fetch outside our memory", (uint32_t)a); return ram + (a - RAM_PA); }
static uint32_t par(uint32_t v) { return !(__builtin_popcount(v) & 1); }
/* The window: level-1 entry 8, 4 KiB pages, translations cached until TLBIALL */
static uint64_t tlb[131072]; static int hang_cp, waiting; static uint64_t wait_t0, slow_t0; static int slowed;
static uint8_t *gpu_va(uint64_t a, int wr)
{
	if (a < 0x200000000ull) return gpu_mem(a);
	uint32_t pg = (a - 0x200000000ull) >> 12; uint64_t t, d; check_idmap();
	if (pg >= 131072) die("past the window", (uint32_t)a);
	if (!tlb[pg]) {
		memcpy(&t, smm + 0x8020, 8); memcpy(&d, ram + ((t & 0xfffffffff000ull) - RAM_PA) + 64, 8);
		if ((d & 3) != 3) die("window not on", 0);
		memcpy(&d, gpu_mem((d & 0xfffffffff000ull) + 8 * (pg >> 9)), 8);
		if ((d & 3) != 3) die("window L2", pg);
		{ uint64_t l3 = (d & 0xfffffffff000ull) + 8 * (pg & 511); memcpy(&d, l3 >= HEAP_PA ? hram + (l3 - HEAP_PA) : gpu_mem(l3), 8); }
		if ((d & 0xfff) != 0xe43) die("window page not mapped", pg);
		tlb[pg] = d & 0xfffffffff000ull;
	}
	t = tlb[pg] + (a & 0xfff); (void)wr;
	if (t < HEAP_PA || t >= HEAP_PA + HEAP_SZ || !hused[(t - HEAP_PA) >> 14]) die("window page is not a live buffer", pg);
	return hram + (t - HEAP_PA);
}
/* One command stream (the ring or an IB): dword i, reads through the GPU's view */
struct strm { uint64_t base; uint32_t pos, len; int ring; };
static uint32_t nxt(struct strm *s)
{
	if (!s->ring && s->pos >= s->len) die("packet runs past its IB", s->pos);
	uint32_t w = g32(gpu_va(s->base + 4ull * s->pos, 0), 0); s->pos++; if (s->ring) s->pos %= 4096; return w;
}
static int svc_writes_ok(uint64_t a) { return svcstop >= 1 && level >= 7 && (a >= 0x200000000ull || a >= blob_pa[4] + 0x8a000); }
static int is_prot(uint32_t r) { for (int i = 0; i < 32; i++) { uint32_t v = gr(0x850 + i), b = v & 0x3ffff, l = v >> 18 & 0x1fff; if (gr(0x84f) && r >= b && r <= b + l) return 1; } return 0; }
static struct strm ibs; static int in_ib; static uint32_t fences;
static void set_int(uint32_t b) { p32(gpub, 0x201 * 4, gr(0x201) | b); p32(gic, 0x200 + 40, 1u << 12); }
/* 0: the packet waits (nothing consumed) */
static int packet(struct strm *s)
{
	struct strm s0 = *s; uint32_t w, h = nxt(s), p[8];
	if (h >> 28 == 7) {
		uint32_t n = h & 0x3fff, op = h >> 16 & 0x7f;
		if ((h >> 15 & 1) != par(n) || (h >> 23 & 1) != par(op) || (h >> 14 & 1) || h >> 24 & 0xf) die("PKT7 parity", h);
		if (op == 0x48) {
			if (n != 8 || me_init || !s->ring) die("PKT7", h);
			for (int i = 0; i < 8; i++) p[i] = nxt(s);
			if (p[0] != 0x2f || p[1] != 3 || p[2] != 0x20000000 || p[3] | p[4] | p[5] | p[6] | p[7]) die("ME_INIT", p[0]);
			if (fault == 20) { p32(gpub, 0x210 * 4, 0x5); *s = s0; hang_cp = 1; return 0; }
			return me_init = 1;
		}
		if (!me_init || level < 6) die("PKT7", h);
		if (op == 0x66) {
			if (n != 1 || (p[0] = nxt(s)) || !zapped) die("SET_SECURE_MODE without the zap", n);
			if (fault == 28) { p32(gpub, 0x210 * 4, 0x5); *s = s0; hang_cp = 1; return 0; }
			return unsecure = 1;
		}
		if (op == 0x3d) {
			if (n < 3) die("MEM_WRITE count", n);
			uint64_t a = nxt(s); a |= (uint64_t)nxt(s) << 32;
			for (uint32_t i = 2; i < n; i++, a += 4) {
				uint32_t v = nxt(s); uint8_t *m = gpu_va(a, 1);
				if ((v >> 16) == 0xc0ff && (v & 0xff00) >= 0x6000 && (v & 0xff00) < 0x7000) { if (!svc_writes_ok(a)) die("stage 6 write too early", v); }
				else if (level < 7 || !svcstop || (v & 0xffff0000) == 0xc0ff0000) {
					if (zapstop < 1 || (zapstop < 5 && v != 0xc0ffee00)) die("DRAM write too early", v);
					if (unsecure ? v == 0xc0ffee00 : v != 0xc0ffee00) die("DRAM write in the wrong mode", v);
				}
				if ((fault == 29 && v == 0xc0ffee01) || (fault == 31 && !unsecure)) continue;
				if (a < 0x200000000ull && *(uint32_t *)((uintptr_t)m & ~0xfffull) == 0) die("DRAM write outside the scratch page", (uint32_t)a);
				p32(m, 0, v);
				if (fault == 32 && v == 0xc0ff2002) p32(m, 40, 7);
			}
			return 1;
		}
		if (level < 7 || !svcstop) die("PKT7 of stage 6 too early", h);
		if (op == 0x46) {
			p[0] = nxt(s);
			if (n == 1) { if (p[0] != 0x18 && p[0] != 0x19) die("event", p[0]); return 1; }
			for (int i = 1; i < 4 && n == 4; i++) p[i] = nxt(s);
			if (n != 4 || p[0] != 0x80000004 || svcstop < 2 || gr(0x885) != p[3]) die("fence packet", p[0]);
			if (fault == 36) return 1;
			if (++fences != p[3]) die("fence order", p[3]);
			p32(gpu_mem(p[1] | (uint64_t)p[2] << 32), 0, p[3]); set_int(1u << 20); return 1;
		}
		if (svcstop < 3) die("IB packets too early", h);
		if (op == 0x3f) {
			if (n != 3 || !s->ring) die("INDIRECT_BUFFER", n);
			for (int i = 0; i < 3; i++) p[i] = nxt(s);
			if (!p[2] || p[2] >> 20) die("IB size", p[2]);
			ibs = (struct strm){ p[0] | (uint64_t)p[1] << 32, 0, p[2], 0 }; p32(gpub, 0x928 * 4, p[0]); p32(gpub, 0x929 * 4, p[1]);
			if ((fault == 43 || fault == 44) && svcstop == 7 && now_ns > 0 && gs_ready) { hang_cp = 1; in_ib = 1; p32(gpub, 0x92a * 4, p[2]); if (fault == 44) set_int(1u << 9); return 0; }
			if (fault == 49 && svcstop == 7 && gs_ready && !slowed) { slowed = 1; slow_t0 = now_ns; }
			return in_ib = 1;
		}
		if (op == 0x73) {
			uint64_t d, a, b = 0; uint32_t v, fl = nxt(s);
			if ((n != 5 && n != 7) || fl & ~(1u << 30)) die("MEM_TO_MEM", n);
			d = nxt(s); d |= (uint64_t)nxt(s) << 32; a = nxt(s); a |= (uint64_t)nxt(s) << 32;
			if (n == 7) { b = nxt(s); b |= (uint64_t)nxt(s) << 32; }
			v = g32(gpu_va(a, 0), 0) + (n == 7 ? g32(gpu_va(b, 0), 0) : 0);
			static int copies; if (fault == 39 && ++copies == 777) v ^= 1;
			p32(gpu_va(d, 1), 0, v); return 1;
		}
		if (op == 0x3c) {
			for (uint32_t i = 0; i < n && i < 6; i++) p[i] = nxt(s);
			if (n != 6 || p[0] != 0x13 || p[4] != 0xffffffff || svcstop < 5) die("WAIT_REG_MEM", n);
			if (g32(gpu_mem(p[1] | (uint64_t)p[2] << 32), 0) == p[3] && fault != 40) return 1;
			*s = s0; if (!waiting) { waiting = 1; wait_t0 = now_ns; } return 0;
		}
		die("PKT7 opcode", op);
	} else if (h >> 28 == 4) {
		uint32_t n = h & 0x7f, r = h >> 8 & 0x3ffff;
		if ((h >> 7 & 1) != par(n) || (h >> 27 & 1) != par(r) || n != 1 || !me_init) die("PKT4", h);
		if (r != 0x88a && !(level >= 7 && svcstop >= 2 && (r == 0x885 || (r == 0x889 && in_ib)))) die("PKT4 register", r);
		if (is_prot(r)) die("CP_PROTECT violation", r);
		w = nxt(s);
		if (r != 0x88a) { p32(gpub, r * 4, w); return 1; }
		marks++;
		if (fault == 21 && marks > 40 * 64) return 1;
		if (fault == 22 && marks == 100) p32(gpu_mem(gr(0x800) | (uint64_t)gr(0x801) << 32), 0x4000 + 64, 1);
		if (fault == 23 && marks > 80 * 64 + 1) p32(gpub, 0x821 * 4, 1);
		p32(gpub, r * 4, w); return 1;
	}
	die("packet", h); return 0;
}
static void cp_run(void)
{
	struct strm rb = { gr(0x800) | (uint64_t)gr(0x801) << 32, gr(0x806), 0, 1 }; uint32_t wp = gr(0x807);
	if (slow_t0 && now_ns - slow_t0 < 5000000000ull) return;
	slow_t0 = 0;
	if (hang_cp || !sqe_on) return;
	if (gr(0x802) != 0x0800020b) die("ring size", gr(0x802));
	if (wp >= 4096) die("WPTR", wp);
	for (;;) {
		if (in_ib) {
			if (ibs.pos == ibs.len) { in_ib = 0; p32(gpub, 0x92a * 4, 0); continue; }
			int go = packet(&ibs); p32(gpub, 0x92a * 4, ibs.len - ibs.pos);
			if (!go) return;
			waiting = 0;
		} else {
			if (rb.pos == wp) return;
			int go = packet(&rb); p32(gpub, 0x806 * 4, rb.pos);
			if (!go || slow_t0) return;
		}
	}
}
static void gpu_tick(void)
{
	if (slow_t0) cp_run();
	if (!waiting) return;
	if (fault != 47 && wait_t0 && now_ns - wait_t0 > 186000000ull) { set_int(1u << 23); wait_t0 = 0; }
	cp_run();
}
/* ---- model TrustZone: the SCM calls in the order and with the arguments mainline uses ---- */
static void zap_smc(const uint64_t in[8], uint64_t out[4], uint64_t *a6)
{
	static uint64_t cur, sess;
	out[0] = out[1] = out[2] = out[3] = 0;
	if (level < 6 || cpstop < 5) die("SMC too early", 0);
	if (sess) { if (in[0] != 1 || *a6 != sess) die("resume of an interrupted call", in[0]); }
	else { if (*a6 || in[5] || in[7]) die("SMC extra arguments", 0); cur = in[0]; }
	if (cur == 0xc2000601) { if (in[1] != 1 || in[2] != 0x02000601) die("probe", in[2]); out[0] = fault == 24 ? -1ull : 0; out[1] = 1; return; }
	if (cur == 0x42000601) { if (in[1] != 1) die("IS_CALL_AVAIL", in[1]); out[1] = 1; return; }
	if (cur == 0x42000207) { if (in[1] != 1) die("IS_SUPPORTED", in[1]); return; }
	if (in[2] != 13) die("PAS id", in[2]);
	if (cur == 0x42000201) {
		if (zapstop < 2 || in[1] != 0x82 || (in[3] & 0xfff) || tz) die("INIT_IMAGE", in[1]);
		if (fault == 27) { out[0] = -12ll; return; }
		if (fault == 33 || intr_n < 3) { intr_n++; out[0] = 1; *a6 = sess = 0x5e55 + intr_n; return; }
		sess = 0;
		if (memcmp(gpu_mem(in[3]), ram + (blob_pa[2] - RAM_PA), blob_len[2])) die("metadata", 0);
		if (fault == 25) { out[0] = -3ll; return; }
		tz_md = in[3]; tz = 1; return;
	}
	if (cur == 0x42000202) {
		if (tz != 1 || in[1] != 3 || in[3] != 0xf0d00000 || in[4] != 0x1000) die("MEM_SETUP", in[3]);
		if (fault == 34) { out[0] = -3ll; return; }
		tz = 2; return;
	}
	if (cur == 0x42000205) {
		if (tz != 2 || zapstop < 3 || in[1] != 1) die("AUTH_AND_RESET", in[1]);
		if (memcmp(carve, ram + (blob_pa[3] - RAM_PA), blob_len[3])) die("zap code", 0);
		mprotect(carve, 0x1000, PROT_NONE);     /* the XPU: any later access is fatal */
		if (fault == 26) { out[0] = -1ll; return; }
		tz = 3; zapped = 1; return;
	}
	die("unexpected SMC", cur);
}
static void cp_wrote(uint32_t r, uint32_t v)
{
	static const uint16_t am[] = {0x842, 0xc01, 0x8601, 0x8e05, 0x9e01, 0xbe05, 0xa601, 0x9601, 0xe00, 0xae01, 0xb601, 0xf810};
	int okr = 0;
	for (unsigned i = 0; i < sizeof(cp_init_list) / sizeof(cp_init_list[0]); i++) okr |= cp_init_list[i].reg == r;
	if (okr && sqe_on && !(r == 0x1f && unsecure && svcstop >= 1 && level >= 7)) die("init list with the SQE running", r);
	if (okr && cpstop < 1) die("init list in the survey", r);
	if (r == 0x830 || r == 0x831 || r == 0x800 || r == 0x801 || r == 0x802 || (r == 0x807 && !sqe_on)) okr = cpstop >= 2 && !sqe_on;
	if (r == 0x808) {
		okr = cpstop >= 3;
		if (v && !sqe_on) {
			for (int i = 0; i < 12; i++) if (gr(am[i]) != 1) die("SQE start in 32-bit mode", am[i]);
			if (gr(0x3c45)) die("SQE start with GBIF halted", 0);
			uint8_t *m = gpu_mem(gr(0x830) | (uint64_t)gr(0x831) << 32);
			if (memcmp(m, ram + (blob_pa[0] - RAM_PA) + 4, blob_len[0] - 4)) die("SQE microcode", 0);
			if (fault == 19) p32(smm + 0x8000, 0x58, 2);
			if (fault == 45) { uint64_t t; memcpy(&t, smm + 0x8020, 8); p32(ram + ((t & 0xfffffffff000ull) - RAM_PA), 64, 0x1000); }
		}
		sqe_on = v;
	}
	if (r == 0x807 && sqe_on) { okr = cpstop >= 4; if (okr) cp_run(); }
	if (level >= 7 && svcstop >= 1 && unsecure) {
		if ((r >= 0x84f && r < 0x870) || r == 0x1f || r == 0x38) okr = gr(0x806) == gr(0x807);
		if (r == 0x37) { okr = 1; p32(gpub, 0x201 * 4, gr(0x201) & ~v); p32(gpub, 0x37 * 4, 0); if (!gr(0x201)) p32(gic, 0x200 + 40, 0); }
	}
	if (!okr) die("unexpected GPU write", r);
}
static void hfi_msg(void)
{
	uint8_t *q = walk(5, g32(gmu, GR(0x1f985))); static const int want[5] = {0, 1, 4, 3, 5};
	uint32_t rd = g32(q, 24 + 40), wr = g32(q, 24 + 44); uint8_t *c = walk(5, g32(q, 24 + 4)), *h = q + 24 + 48;
	if (g32(q, 0) || g32(q, 4) != 54 || g32(q, 24 + 8) != 0xa00 || g32(h, 8) != 0xa04) die("HFI table", 0);
	if (rd == wr) die("doorbell without a message", 0);
	uint32_t m[160], hdr = g32(c, 4 * rd), n = (hdr >> 8) & 0xff;
	if (n > 160 || rd + n != wr) die("HFI size", hdr);
	for (uint32_t i = 0; i < n; i++) m[i] = g32(walk(5, g32(q, 24 + 4) + 4 * (rd + i)), 0);
	if (msgs > 4 || (int)(hdr & 0xff) != want[msgs]) die("HFI order", hdr);
	if (msgs == 0 && (m[2] != 0x60200000 || m[3] != 0x4000 || m[4] != 1)) die("INIT", m[2]);
	if (msgs == 0) walk(4, m[2] + 0x3ffc);
	if (msgs == 1 && m[1] != 0x100a0000) die("FW_VER", m[1]);
	if (msgs == 2 && (n != 43 || m[1] != 7 || m[2] != 2 || m[5] != 0x400201 || m[6] != 253000 || m[15] != 0x1800706 ||
	    m[16] != 800000 || m[37] != 0x400202 || m[38] != 200000)) die("PERF_TBL", n);
	if (msgs == 3 && (n != 160 || m[6] != 0x50074 || m[24] != 0x50000 || m[25] != 0x50004 || m[26] != 0x50080)) die("BW_TBL", m[6]);
	msgs++; p32(q, 24 + 40, wr);
	uint32_t w = g32(h, 44), a[4] = { 126 | 4 << 8, hdr, fault == 8, 0x100a0003 }; uint8_t *r = walk(5, g32(h, 4));
	for (int i = 0; i < 4; i++) p32(r, 4 * (w + i), a[i]);
	p32(h, 44, w + 4); p32(gmu, GR(0x1f992), g32(gmu, GR(0x1f992)) | 1);
}
static void gmu_wrote(uint32_t off, uint32_t val)
{
	uint32_t r = off / 4 + 0x6a000 / 4;
	if (r == 0x1f994) {             /* HOST2GMU_INTR_SET */
		p32(gmu, off, 0);
		if (!cm3) die("doorbell to a stopped GMU", val);
		if (val == 1) { if (!hfi_up) die("HFI before start", 0); hfi_msg(); return; }
		if (val == 1u << 31) return;    /* clear OOB_DCVS */
		if (val == 1u << 22) {
			if (g32(gmu, GR(0x1cbf8)) || g32(gmu, GR(0x1cbf9)) != 1 || g32(gmu, GR(0x1cbfa)) != 2) die("rail vote", 0);
			gx = 1; p32(cc, 0x100c, 1u << 31);
		} else if (val == 1u << 16) { if (msgs != 5) die("OOB_GPU before HFI", 0); gpu_oob = 1; }
		else if (val == 1u << 23) { uint32_t v = g32(gmu, GR(0x1cbfd)); if (!gpu_oob || g32(gmu, GR(0x1cbfe)) != 0xff0ff || (v != 0x30000001 && (svcstop < 6 || !unsecure || (v != 0x30000003 && v != 0x30000004)))) die("DCVS", v);
			int no = (fault == 41 && v == 0x30000004) || (fault == 42 && v == 0x30000003); p32(gmu, GR(0x1cbff), no); if (!no) perf = v & 0xf; }
		else die("unknown doorbell", val);
		if (fault != 7) p32(gmu, GR(0x1f992), g32(gmu, GR(0x1f992)) | val << 8);
	} else if (r == 0x1f991) { p32(gmu, off, 0); p32(gmu, GR(0x1f992), g32(gmu, GR(0x1f992)) & ~val); }
	else if (r == 0x1a881) { if (!gx || val != 0x778000) die("SPTPRAC", val); p32(gmu, GR(0x1f8d0), 0x28); }
	else if (r == 0x1f986) { if (!gx) die("HFI start before the rail", 0); hfi_up = 1; p32(gmu, GR(0x1f980), 1); }
	else if (r == 0x1f800 || r == 0x1f9c0) { }
	if (off == GR(REG_A6XX_GMU_CM3_SYSRESET)) {
		if (val) { cm3 = 0; return; }
		if (memcmp(gmu + GR(REG_A6XX_GMU_CM3_ITCM_START), fwimg, 32768)) die("firmware not in the TCMs", 0);
		if (g32(gmu, GR(0x1f982)) != 0x06019000) die("chip id", g32(gmu, GR(0x1f982)));
		if (g32(pcfg, 0x1140 * 4) != 0x80000001 || g32(pcfg, (0x1540 + 0x96 + 12) * 4) != 0x300a0 || g32(pseq, 0) != 0xfebea1e1) die("PDC", g32(pcfg, (0x1540 + 0x96 + 12) * 4));
		if (g32(gmu, GR(0x23580)) != 0xa7a506a0) die("RSCC", 0);
		walk(4, 0x4000); walk(5, 0x7f000); walk(5, 0x60000000); walk(5, g32(gmu, GR(0x1f900)) & ~0xfffu);
		cm3 = 1;
		if (fault == 11) p32(smm + 0x8000 + 0x1000 * 7, 0x58, 2);
		if (fault != 6) p32(gmu, GR(REG_A6XX_GMU_CM3_FW_INIT_RESULT), 0xbabeface);
	}
}
static uint64_t smmu_rd64(vm_offset_t b, uint32_t o) { return gpu_rd(b, o) | (uint64_t)gpu_rd(b, o + 4) << 32; }
static void smmu_wr64(vm_offset_t b, uint32_t o, uint64_t v) { gpu_wr(b, o, (uint32_t)v); gpu_wr(b, o + 4, (uint32_t)(v >> 32)); }
static uint32_t gpu_rd(vm_offset_t base, uint32_t off)
{
	uint8_t *b = (uint8_t *)base; static uint32_t ticks = 0xffffff00u;
	check(b, off);
	if (b == gpub && off == 0x980 * 4) return ticks += 19200;
	if (b == gcc && off == 0x35f28) {       /* debug counter: done follows the enable bit */
		uint32_t ctl = g32(gcc, 0x35f24), sel = g32(cc, 0x1568) & 0xff, t = ctl & 0xfffff;
		uint32_t khz = sel == 0x19 ? 200000 : !gx || (sel == 0xc && fault == 9) ? 0 : sel == 0xc || sel == 0x1a ? (perf == 3 ? 430000 : perf == 4 ? 565000 : 253000) : 19200;
		if (!(ctl >> 20 & 1)) return 0;
		if (g32(gcc, 0x35f08) != 0x107 || g32(gcc, 0x35008) != 3 || !(g32(gcc, 0x2c008) & 1)) die("clock counter set-up", off);
		return 1u << 25 | (uint32_t)((uint64_t)khz * t / 8 / 4800);
	}
	if (b == gmu && off == 0x1f888u * 4 - 0x6a000u) return ticks += 19200;
	if (b == gmu && off == 0x1f889u * 4 - 0x6a000u) return ticks < 0x80000000u;
	if (b == gpub && off == 0x213 * 4) { check_idmap(); return fault == 15 ? 1u << 24 : 0; }
	return g32(b, off);
}
static void gpu_wr(vm_offset_t base, uint32_t off, uint32_t val)
{
	uint8_t *b = (uint8_t *)base;
	check(b, off);
	if (b >= ram && b < ram + RAM_SZ) {
		if (b != ram + (blob_pa[4] - RAM_PA) || off >= (level >= 4 && gpu_oob ? 0x8a000 : 0x89000)) die("write outside GMU memory", off);
		p32(b, off, val); return;
	}
	if (level < 3 || !stop) { if (b == gmu || b == pcfg || b == pseq || b == gpub || (b >= smm && b < smm + 0x10000)) die("write in a read-only step", off); }
	if (b == gmu) { p32(b, off, val); gmu_wrote(off, val); return; }
	if (b == pcfg || b == pseq) {
		if (fault == 10 && off == 0x1148 * 4 + 0) val = 5;
		if (b == pcfg && (val == 0x10108)) val = 0x10100;       /* as the Pixel reads it back */
		p32(b, off, val); return;
	}
	if (b == carve) {
		if (tz != 2 || zapstop < 3 || off >= blob_len[3]) die("carve-out write", off);
		p32(b, off, fault == 30 && off == 0x40 ? val ^ 1 : val); return;
	}
	if (b == gpub) {
		uint32_t r = off / 4;
		if (level < 5) die("GPU block write", off);
		if (r == 0x16 || r == 0x534 || (fault == 35 && r == 0x860) || (fault == 17 && r == 0x3c45) || (fault == 18 && r == 0xae01)) { cp_wrote(r, val); return; }
		if (r == 0xe0d) val &= ~0xfffu;         /* as on the Pixel */
		p32(b, off, val); cp_wrote(r, val); return;
	}
	if (b == smm) {
		if (off >= 0x800 && off < 0x860) { if ((fault == 5 || (fault == 13 && gpu_oob)) && val >> 31) val = 0; p32(b, off, val); return; }
		if ((off >= 0xc00 && off < 0xc60) || off == 0x68 || off == 0x70 || off == 0) { p32(b, off, val); return; }
		die("unexpected SMMU write", off);
	}
	if (b > smm && b < smm + 0x10000) {
		if (b == smm + 0x8000 && (level < 4 || !gpu_oob)) die("write to the GPU's own bank", off);
		if (off == 0x58 && fault == 19 && sqe_on) return;
		if (b == smm + 0x8000 && off == 0x618 && fault != 37) memset(tlb, 0, sizeof(tlb));
		if (b == smm + 0x8000 && off == 0x7f0 && fault == 38 && svcstop >= 3 && unsecure && gr(0x84f)) p32(b, 0x7f4, 1);
		if (off == 0x58) val = fault == 14 && b == smm + 0x8000 ? 2 : 0;
		p32(b, off, val); return;
	}
	if ((b == gcc && (off == 0x35008 || off == 0x3500c || off == 0x35f08 || off == 0x35f24 || off == 0x2c008)) ||
	    (b == cc && (off == 0x1568 || off == 0x10fc || off == 0x1100))) { p32(b, off, val); return; }
	printf("SIM WRITE %s+%#x = %#010x\n", b == gcc ? "gcc" : b == cc ? "gpucc" : "?", off, val);
	if (b == gcc && off == 0x52008) {
		if ((val ^ g32(gcc, off)) & ~0x180u) die("foreign GCC vote changed", val);
	} else if (b == gcc && (off == 0x45004 || off == 0x2d038 || off == 0x4500c || off == 0x45014)) {
		if ((val & 1) && (off == 0x45004 || off == 0x2d038 || cx_on())) val &= ~(1u << 31);
	} else if (b == cc && off == 0x106c) {
		p32(cc, 0x1540, (val & 1) || fault == 1 ? 0 : 1u << 31);
	} else if (b == cc && off == 0x1124) {
		if ((val & 0x71f) != 0x602) die("wrong GMU clock", val);
	} else if (b == cc && off == 0x1120) {
		if (!(g32(gcc, 0x52008) & 0x100)) die("RCG switched without GPLL0-div", off);
		if (fault != 3) val &= ~1u;
	} else if (b == cc && (off == 0x1078 || off == 0x109c || off == 0x1098 || off == 0x108c)) {
		if (val & 1) val &= ~(1u << 31);
	} else die("unexpected write", off);
	p32(b, off, val);
}

int main(int c, char **v)
{
	if (c > 8) fault = atoi(v[8]);
	if (c > 9) stop = atoi(v[9]);
	if (c > 10) cpstop = atoi(v[10]);
	if (c > 11) zapstop = atoi(v[11]);
	if (c > 12) svcstop = atoi(v[12]);
	gic = pg(0x1000); hcpu = pg(HEAP_SZ); hram = pg(HEAP_SZ); hsync = pg(HEAP_SZ); memset(hram, 0x5a, HEAP_SZ); memset(hsync, 0x5a, HEAP_SZ); memset(hcpu, 0x5a, HEAP_SZ);
	if (fault == 46) p32(gic, 0x100 + 40, 1u << 12);
	smm = pg(0x10000); pcfg = pg(0x10000); pseq = pg(0x10000); gpub = pg(0x40000); carve = pg(0x1000); memset(carve, 0xaf, 0x1000); p32(gpub, 0x3c46 * 4, 3); p32(gpub, 0xf400 * 4, 1); p32(gpub, 0x16 * 4, 0xdeafbead); p32(gpub, 0x17 * 4, 0xdeafbead); p32(gpub, 0x534 * 4, 0xdeafbead);
	if (fault == 17) p32(gpub, 0x3c45 * 4, 1);
	p32(smm, 0x20, 1u << 30 | 0xfu << 9 | 24); p32(smm, 0x24, 2u << 28 | 8); p32(smm, 0x28, 1u << 12 | 1 << 4 | 1);
	gcc = pg(0x1f0000); cc = pg(0x9000); gmu = pg(0x31000); cxm = pg(0x1000);
	p32(gcc, 0x45004, fault == 2 ? 1u << 31 : 1); p32(gcc, 0x52008, 0x40000201); p32(gcc, 0x4514c, 1);
	p32(gcc, 0x2d038, 1u << 31); p32(gcc, 0x4500c, 1u << 31); p32(gcc, 0x45014, 1u << 31);
	p32(gmu, GR(REG_A6XX_GMU_CM3_SYSRESET), 1);
	p32(cc, 0x106c, 0x00222001); p32(cc, 0x1078, 1);
	p32(cc, 0x109c, 1u << 31); p32(cc, 0x1098, 1u << 31); p32(cc, 0x108c, 1u << 31);
	if (fault == 4) { p32(cc, 0x106c, 0x8000); p32(cc, 0x1540, 1u << 31); }
	if (fault == 16) p32(smm + 0x8000, 0, 1);
	if (c < 5) return 2;
	if (c > 5) level = atoi(v[5]);
	if (c > 6) missing = atoi(v[6]);
	if (c > 7) badrange = atoi(v[7]);
	rsc = pg(0x4000); db = pg(0x20000); qf = pg(0x1000); ram = pg(RAM_SZ);
	uint64_t at = 0x4000;
	for (int i = 0; i < 4; i++) {
		int f = open(v[i + 1], O_RDONLY); ssize_t n = read(f, ram + at, 0x100000);
		if (n <= 0) return 2;
		if (i == 1) fwimg = ram + at;
		blob_pa[i] = RAM_PA + at; blob_len[i] = n; at += (n + 0x3fff) & ~0x3fffull;
	}
	blob_pa[4] = RAM_PA + at; blob_len[4] = 0x100000;
	p32(rsc, 0, 0x00020000); p32(rsc, 0xc, (16u << 27) | (9u << 12));
	p32(db, 0, 1); p32(db, 4, 0x0c0330db);
	/* this phone's ARC and BCM entries (stage 0 log) and one VRM entry */
	static const uint16_t gfx[] = {0, 64, 128, 192, 256, 320, 384, 416}, mx[] = {0, 16, 64, 128, 192, 256, 320, 384},
	    cxl[] = {0, 16, 64, 128, 192, 256, 384}, xo[] = {0, 32, 80, 128}, bcm[] = {0, 32, 4, 0};
	const struct { uint16_t sl; const char *id; uint32_t addr; uint16_t len; const uint16_t *d; } e[] = {
	    {3, "cx.lvl", 0x30000, 14, cxl}, {3, "mx.lvl", 0x30010, 16, mx}, {3, "gfx.lvl", 0x30050, fault == 12 ? 6 : 16, gfx}, {3, "xo.lvl", 0x300a0, 8, xo},
	    {5, "MC0", 0x50000, 8, bcm}, {5, "SH0", 0x50004, 8, bcm}, {5, "CN0", 0x50074, 8, bcm}, {5, "ACV", 0x50080, 8, bcm}, {4, "smpa3", 0x40600, 0, bcm}};
	int hn = -1;
	for (int i = 0; i < 9; i++) {
		uint32_t d = 0x400 + 0x20 * i, o = 144 + 24 * i;
		if (!i || e[i].sl != e[i - 1].sl) { uint32_t h = 8 + 16 * ++hn; p16(h, e[i].sl); p16(h + 2, 24 * i); p16(h + 4, 0x400); p16(h + 8, 1); }
		uint16_t n; memcpy(&n, db + 8 + 16 * hn + 6, 2); p16(8 + 16 * hn + 6, n + 1);
		memcpy(db + o, e[i].id, strlen(e[i].id)); p32(db, o + 16, e[i].addr); p16(o + 20, e[i].len); p16(o + 22, d - 0x400);
		memcpy(db + 144 + d, e[i].d, e[i].len);
	}
	qf[0x15] = 169;
	mprotect(rsc, 0x4000, PROT_READ); mprotect(db, 0x20000, PROT_READ); mprotect(qf, 0x1000, PROT_READ); mprotect(ram, at, PROT_READ);
	sweet_gpu_init();
	if (hlive && hlive != 0x100000 >> 14 /* the window tables stay */ && level >= 7 && !gs_dead && svcstop >= 3) die("kernel memory leaked", hlive);
	printf("SIM: %llu s of simulated time\n", (unsigned long long)(now_ns / 1000000000ull));
	return 0;
}
