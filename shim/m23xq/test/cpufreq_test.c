/*
 * Host test for bsd/dev/sweet_cpufreq.c on fake registers. The frequencies
 * are the ones the M23's Linux lists; the core counts are assumed.
 * Build: the kernel file without its <> includes and barriers, next to this.
 */
#include "gpu_stub/k.h"
#include <stdlib.h>
#define ARM64_BOARD_CONFIG_SWEET 1
#include "sweet_cpufreq.c"
static uint8_t regs[3][0x1000] __attribute__((aligned(8))); static int arg, bigarg, bad;
static const unsigned sm[] = {300000,576000,768000,1017600,1248000,1324800,1516800,1612800,1708800,1804800};
static const unsigned bg[] = {300000,787200,979200,1036800,1248000,1401600,1555200,1766400,1900800,2073600,2131200,2208000};
static const unsigned l3[] = {300000,556800,806400,940800,1209600,1459200};
static uint32_t *R(int d, unsigned o) { return (uint32_t *)(regs[d] + o); }
static void fill(int d, const unsigned *k, unsigned n, unsigned cc)
{
	for (unsigned i = 0; i <= n; i++) { unsigned f = k[i < n ? i : n - 1];
		*R(d, 0x110 + 32 * i) = (f == 300000 ? 0 : 1u << 30) | cc << 16 | (f == 300000 ? 0 : f / 19200); }
	*R(d, 0) = 1;
}
vm_offset_t ml_io_map(vm_offset_t p, vm_size_t n) { (void)n; return (vm_offset_t)regs[p == 0x18321000 ? 0 : p == 0x18323000 ? 1 : p == 0x18325800 ? 2 : (abort(), 0)]; }
int PE_parse_boot_argn(const char *n, void *p, int l) { (void)l; int v = !strcmp(n, "sweetcpumhz") ? arg : !strcmp(n, "sweetbig") ? bigarg : 0; if (!v) return 0; *(int *)p = v; return 1; }
int kernel_thread_start(void (*f)(void *, wait_result_t), void *a, thread_t *t) { (void)f; (void)a; *t = 0; return 0; }
uint64_t sim_now(void) { return 0; } void sim_deadline(uint64_t d) { (void)d; } void sim_block(void) {} void sim_delay(unsigned u) { (void)u; }
static void run(const char *w, int mhz, unsigned s0, unsigned l0, unsigned s1, unsigned l1, unsigned dcvs, unsigned en, unsigned skip)
{
	memset(regs, 0, sizeof(regs)); fill(0, l3, 6, 0); fill(1, sm, 10, 6); fill(2, bg, 12, 2);
	if (skip) *R(1, 0x110 + 32 * 9) = 1u << 30 | 5u << 16 | 94;
	*R(1, 0x920) = s0; *R(0, 0x920) = l0; *R(2, 0x920) = 3; *R(1, 0xbc) = dcvs; *R(1, 0) = en; arg = mhz;
	static uint8_t was[3][0x1000]; memcpy(was, regs, sizeof(was));
	sweet_cpufreq_init();
	unsigned a = *R(1, 0x920), b = *R(0, 0x920), other = 0;
	for (unsigned c = 1; c < 6; c++) if (*R(1, 0x920 + 4 * c) != (dcvs && s1 != s0 ? s1 : 0)) other++;
	for (int d = 0; d < 3; d++) for (unsigned o = 0; o < 0x1000; o += 4)
		if (*R(d, o) != *(uint32_t *)(was[d] + o) && !(d < 2 && o >= 0x920 && o < 0x920 + (d ? 24 : 4))) other++;
	unsigned g = *R(2, 0x920), gw = bigarg == 1767 ? 7 : bigarg == 2208 ? 11 : 3; if (g == gw && gw != 3) other--;
	int ok = g == gw && a == s1 && b == l1 && !other; bad += !ok;
	printf("%s %s: small row %u (want %u), l3 row %u (want %u), other writes %u\n\n", ok ? "PASS" : "FAIL", w, a, s1, b, l1, other);
}
int main(void)
{
	run("report only", 0, 2, 1, 2, 1, 0, 1, 0);
	run("1517", 1517, 2, 1, 6, 3, 0, 1, 0);
	run("1805", 1805, 2, 1, 9, 5, 0, 1, 0);
	run("top row not for all cores", 1805, 2, 1, 8, 5, 0, 1, 1);
	run("already faster", 1517, 9, 5, 9, 5, 0, 1, 0);
	run("per core", 1517, 2, 1, 6, 3, 1, 1, 0);
	run("cap below the table", 200, 2, 1, 2, 1, 0, 1, 0);
	run("unknown state", 1517, 20, 1, 20, 3, 0, 1, 0);
	bigarg = 1767; run("big 1767, small untouched", 0, 6, 4, 6, 4, 0, 1, 0);
	bigarg = 2208; run("big 2208", 0, 6, 4, 6, 5, 0, 1, 0);
	printf("%d failed\n", bad); return bad != 0;
}
