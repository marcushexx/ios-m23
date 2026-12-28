/*
 * Host test for sweet_rpmh_ddr_init() in bsd/dev/sweet_rpmh.c on a fake
 * RPMh controller and command database. Build: the kernel file without its
 * <> includes and barriers and with rh_write() calling hook(), next to this.
 */
#include "gpu_stub/k.h"
#include <stdlib.h>
#define ARM64_BOARD_CONFIG_SWEET 1

static void hook(vm_offset_t base, uint32_t off, uint32_t value);
#define Z_WAITOK_ZERO 0
#define kalloc_data(n, f) calloc(1, n)
#define kfree_data(p, n) free(p)
#include "sweet_rpmh.c"
static uint32_t rsc[0x4000], tcs[0xc00], db[0x8000];
static int arg = -1, dead, busy, nsent, bad;
static uint32_t sent[8][2];
static uint64_t now;
uint64_t sim_now(void) { return now += 1000000; }
void sim_deadline(uint64_t d) { (void)d; } void sim_block(void) {} void sim_delay(unsigned u) { (void)u; }
vm_offset_t ml_io_map(vm_offset_t p, vm_size_t n)
{ (void)n; return (vm_offset_t)(p == RH_RSC_PA ? rsc : p == RH_TCS_PA ? tcs : p == RH_DB_PA ? db : (abort(), db)); }
int PE_parse_boot_argn(const char *n, void *p, int l) { (void)l; if (strcmp(n, "sweetddr") || arg < 0) return 0; *(int *)p = arg; return 1; }
static void hook(vm_offset_t base, uint32_t off, uint32_t value)
{
	if (base != (vm_offset_t)tcs) abort();
	if (off == RH_IRQ_CLEAR) { tcs[RH_IRQ_STATUS / 4] &= ~value; return; }
	for (unsigned t = 0; t < 8; t++) {
		uint32_t b = t * RH_TCS_STRIDE;
		if (off != b + RH_CONTROL || !(value & RH_TRIGGER)) continue;
		for (unsigned c = 0; c < 16; c++) if (tcs[(b + RH_ENABLE) / 4] & 1u << c) {
			sent[nsent][0] = tcs[(b + RH_ADDR + c * RH_CMD_STRIDE) / 4]; sent[nsent++][1] = tcs[(b + RH_DATA + c * RH_CMD_STRIDE) / 4];
			if (!dead) tcs[(b + RH_CMD_STATUS + c * RH_CMD_STRIDE) / 4] = RH_ISSUED | RH_COMPLETE;
		}
		if (!dead) tcs[RH_IRQ_STATUS / 4] |= 1u << t;
	}
}
static void put16(unsigned o, unsigned v) { ((uint16_t *)db)[o / 2] = (uint16_t)v; }
static void run(const char *w, int a, int d, int bz, int want, uint32_t v)
{
	memset(rsc, 0, sizeof(rsc)); memset(tcs, 0, sizeof(tcs)); memset(db, 0, sizeof(db)); memset(sent, 0, sizeof(sent));
	rh_rsc = rh_tcs = rh_db = 0; rh_poisoned = false; rh_lock = 0; nsent = 0; arg = a; dead = d; busy = bz;
	rsc[0] = 0x10900; rsc[1] = 0x4010100; rsc[3] = 0x80008104;
	for (unsigned t = 0; t < 8; t++) tcs[(t * RH_TCS_STRIDE + RH_STATUS) / 4] = 1;
	if (bz) for (unsigned t = 0; t < 2; t++) tcs[(t * RH_TCS_STRIDE + RH_ENABLE) / 4] = 1;
	db[0] = 1; db[1] = RH_DB_MAGIC;
	put16(8, 5); put16(10, 0); put16(12, 0x100); put16(14, 3);
	const char *names[] = { "MC0", "SH0", "ACV" }; const uint32_t at[] = { 0x50000, 0x50004, 0x50080 };
	for (unsigned i = 0; i < 3; i++) { uint32_t e = RH_DB_HEADER + 24 * i; memcpy((char *)db + e, names[i], 3); db[(e + 16) / 4] = at[i]; put16(e + 20, 8); put16(e + 22, 8 * i); }
	sweet_rpmh_ddr_init();
	int ok = nsent == want;
	for (int i = 0; ok && want == 3 && i < 3; i++) ok = sent[i][0] == at[i] && sent[i][1] == (0x60000000u | (i < 2 ? v << 14 | v : 8u));
	if (want == 3) for (unsigned t = 0; t < 8; t++) ok &= !tcs[(t * RH_TCS_STRIDE + RH_ENABLE) / 4] && !tcs[(t * RH_TCS_STRIDE + RH_CONTROL) / 4];
	bad += !ok; printf("%s %s: %d sent, first %#x=%#x\n\n", ok ? "PASS" : "FAIL", w, nsent, sent[0][0], sent[0][1]);
}
int main(void)
{
	run("default", -1, 0, 0, 3, 0x3fff); run("sweetddr=1", 1, 0, 0, 3, 0x3fff); run("sweetddr=4000", 4000, 0, 0, 3, 4000);
	run("sweetddr=0", 0, 0, 0, 0, 0); run("out of range", 20000, 0, 0, 0, 0);
	run("no answer: one try only", -1, 1, 0, 1, 0); run("both slots in use", -1, 0, 1, 0, 0);
	printf("%d failed\n", bad); return bad != 0;
}
