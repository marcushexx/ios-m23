/*
 * Host test of the M23 GPU stages 0 and 1 (patches 0094, 0095): the real sweet_rpmh.c and
 * sweet_gpu.c run on fake memory, with the firmware files given as arguments
 * SQE GMU ZAP-MDT ZAP-B02 and a made-up cmd-db. MMIO writes trap: the
 * registers and the cmd-db are mapped read-only while the thread runs.
 * Stage 1 registers are simulated: an access that would hang the bus, a write
 * outside the expected list or any access to the GPU block itself is fatal.
 * The model follows the vendor drivers; it says nothing about the hypervisor.
 */
#include "gpu_stub/k.h"
#include <sys/mman.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#define ARM64_BOARD_CONFIG_SWEET 1
#define SWEET_GPU_HOST_TEST 1
static uint32_t gpu_rd(vm_offset_t base, uint32_t off);
static void gpu_wr(vm_offset_t base, uint32_t off, uint32_t val);
#include "sweet_rpmh.c"
#include "sweet_gpu.c"

static uint8_t *rsc, *db, *qf, *ram;
static uint64_t blob_pa[4], blob_len[4];
static uint8_t *gcc, *cc, *gmu, *cxm;
static int fault;       /* 1 GDSC never comes up, 2 cfg_ahb off at start, 3 RCG stuck, 4 CX already on */
static int level = 1, missing = -1, badrange = -1;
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
	fprintf(stderr, "UNEXPECTED MAP %#lx+%#lx\n", (long)pa, (long)len); exit(3);
}
vm_offset_t ml_static_ptovirt(uint64_t pa) { return (vm_offset_t)ram + (pa - RAM_PA); }
int PE_parse_boot_argn(const char *n, void *p, int s) { if (!strcmp(n, "sweetgpu")) { memcpy(p, &level, s); return 1; } return 0; }
int SecureDTLookupEntry(void *b, const char *p, DTEntry *e) { (void)b; *e = p; return kSuccess; }
int SecureDTGetProperty(DTEntry e, const char *n, void const **v, unsigned *s)
{
	static uint64_t base = RAM_PA, size = RAM_SZ; static DTMemoryMapRange r[4];
	(void)e;
	if (!strcmp(n, "dram-base")) { *v = &base; *s = 8; return kSuccess; }
	if (!strcmp(n, "dram-size")) { *v = &size; *s = 8; return kSuccess; }
	for (int i = 0; i < 4; i++) if (!strcmp(n, gpu_blob_names[i])) {
		if (i == missing) return 1;
		r[i].paddr = blob_pa[i]; r[i].length = i == badrange ? RAM_SZ * 2 : blob_len[i];
		*v = &r[i]; *s = sizeof(r[i]); return kSuccess;
	}
	return 1;
}
int kernel_thread_start(void (*f)(void *, wait_result_t), void *a, thread_t *t) { *t = 0; f(a, 0); return KERN_SUCCESS; }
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
}
static uint32_t gpu_rd(vm_offset_t base, uint32_t off)
{
	uint8_t *b = (uint8_t *)base; static uint32_t ticks = 0xffffff00u;
	check(b, off);
	if (b == gmu && off == 0x1f888u * 4 - 0x6a000u) return ticks += 19200;
	if (b == gmu && off == 0x1f889u * 4 - 0x6a000u) return ticks < 0x80000000u;
	return g32(b, off);
}
static void gpu_wr(vm_offset_t base, uint32_t off, uint32_t val)
{
	uint8_t *b = (uint8_t *)base;
	check(b, off);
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
	gcc = pg(0x1f0000); cc = pg(0x9000); gmu = pg(0x31000); cxm = pg(0x1000);
	p32(gcc, 0x45004, fault == 2 ? 1u << 31 : 1); p32(gcc, 0x52008, 0x40000201); p32(gcc, 0x4514c, 1);
	p32(gcc, 0x2d038, 1u << 31); p32(gcc, 0x4500c, 1u << 31); p32(gcc, 0x45014, 1u << 31);
	p32(cc, 0x106c, 0x00222001); p32(cc, 0x1078, 1);
	p32(cc, 0x109c, 1u << 31); p32(cc, 0x1098, 1u << 31); p32(cc, 0x108c, 1u << 31);
	if (fault == 4) { p32(cc, 0x106c, 0x8000); p32(cc, 0x1540, 1u << 31); }
	if (c < 5) return 2;
	if (c > 5) level = atoi(v[5]);
	if (c > 6) missing = atoi(v[6]);
	if (c > 7) badrange = atoi(v[7]);
	rsc = pg(0x4000); db = pg(0x20000); qf = pg(0x1000); ram = pg(RAM_SZ);
	uint64_t at = 0x4000;
	for (int i = 0; i < 4; i++) {
		int f = open(v[i + 1], O_RDONLY); ssize_t n = read(f, ram + at, 0x100000);
		if (n <= 0) return 2;
		blob_pa[i] = RAM_PA + at; blob_len[i] = n; at += (n + 0x3fff) & ~0x3fffull;
	}
	p32(rsc, 0, 0x00020000); p32(rsc, 0xc, (16u << 27) | (9u << 12));
	p32(db, 0, 1); p32(db, 4, 0x0c0330db);
	/* slave ARC: 1 entry gfx.lvl, levels 0 16 48; slave BCM: MC0; slave VRM: smpa3 */
	const struct { uint16_t sl; const char *id; uint32_t addr; uint16_t len; } e[3] =
	    {{3, "gfx.lvl", 0x30050, 6}, {5, "MC0", 0x50000, 8}, {4, "smpa3", 0x40600, 0}};
	for (int i = 0; i < 3; i++) {
		uint32_t h = 8 + 16 * i, eo = 24 * i, d = 0x200 + 0x20 * i, o = 144 + eo;
		p16(h, e[i].sl); p16(h + 2, eo); p16(h + 4, d); p16(h + 6, 1); p16(h + 8, 1);
		strncpy((char *)db + o, e[i].id, 8); p32(db, o + 16, e[i].addr); p16(o + 20, e[i].len); p16(o + 22, 0);
	}
	p16(144 + 0x200 + 2, 16); p16(144 + 0x200 + 4, 48);
	p32(db, 144 + 0x220, 1804000); p16(144 + 0x224, 4); p16(144 + 0x226, 0);
	qf[0x15] = 169;
	mprotect(rsc, 0x4000, PROT_READ); mprotect(db, 0x20000, PROT_READ); mprotect(qf, 0x1000, PROT_READ); mprotect(ram, RAM_SZ, PROT_READ);
	sweet_gpu_init();
	return 0;
}
