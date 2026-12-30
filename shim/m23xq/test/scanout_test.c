/*
 * Host test for bsd/dev/sweet_scanout.c against made-up display and SMMU registers.
 *   gcc -Wall -Wextra -Werror scanout_test.c -DSRC='"<xnu>/bsd/dev/sweet_scanout.c"' && ./a.out
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ARM64_BOARD_CONFIG_SWEET 1
#define SO_HOST_TEST 1

static uint32_t mdp[0x84000 / 4], smmu[0x1000 / 4], shown[0x84000 / 4], arg;
static int writes, ms_left, stuck, slept;

static uint32_t so_rd(uint32_t off) { return mdp[off / 4]; }
static uint32_t so_smmu_rd(uint32_t off) { return smmu[off / 4]; }
static void so_wr(uint32_t off, uint32_t v) { mdp[off / 4] = v; writes++; if (off == 0x2018) ms_left = 7; }
static bool so_map(void) { return true; }
static void
IOSleep(unsigned ms)
{
	slept += ms;
	if (!stuck && ms_left && (ms_left -= ms) == 0) { mdp[0x2018 / 4] = 0; memcpy(shown, mdp, sizeof(mdp)); }
}
static void PE_parse_boot_argn(const char *n, void *v, int s) { assert(!strcmp(n, "sweetscan") && s == 4); memcpy(v, &arg, 4); }
#include SRC

#define W 1080u
#define H 2408u
static uint32_t base;
static void
reset(uint32_t b, uint32_t mode)
{
	memset(mdp, 0, sizeof(mdp)); memset(smmu, 0, sizeof(smmu));
	base = b; arg = mode; writes = stuck = slept = 0; so_pipe = -1;
	mdp[0x2000 / 4] = 0x1000002;
	mdp[b / 4] = mdp[(b + 0xc) / 4] = H << 16 | W;
	mdp[(b + 0x14) / 4] = 0xa0000000; mdp[(b + 0x24) / 4] = 4320;
	smmu[0x20 / 4] = 4; smmu[0x808 / 4] = 0x80020800; smmu[0xc08 / 4] = 1u << 16;  /* bypass */
}
static int init(void) { return sweet_so_init(0xa0000000, W, H, 4320); }
#define OFF(change) do { reset(0x5000, 2); change; assert(init() == 0 && writes == 0); assert(!sweet_so_flip(0xe0000000, 4608, 22, 14) && writes == 0); } while (0)

int
main(void)
{
	static const uint32_t pipes[3] = { 0x5000, 0x25000, 0x29000 };
	for (int i = 0; i < 3; i++) {
		reset(pipes[i], 2);
		assert(init() == 1 && writes == 0);
		assert(sweet_so_flip(0xe1000000, 4608, 22, 14) && slept == 7);
		assert(shown[(base + 0x14) / 4] == 0xe1000000 && shown[(base + 0x24) / 4] == 4608);
		assert(shown[(base + 8) / 4] == (14u << 16 | 22) && shown[base / 4] == (H << 16 | W));
		assert(sweet_so_restore() && shown[(base + 0x14) / 4] == 0xa0000000);
		assert(shown[(base + 0x24) / 4] == 4320 && shown[(base + 8) / 4] == 0);
	}
	OFF(arg = 0); OFF(arg = 1);
	OFF(mdp[0x5014 / 4] = 0xa0100000);                      /* elsewhere */
	OFF(mdp[0x25014 / 4] = 0xa0000000);                     /* two pipes */
	OFF(mdp[0x5000 / 4] = H << 16 | 540);                   /* split */
	OFF(mdp[0x5024 / 4] = 4352); OFF(mdp[0x5a04 / 4] = 1); OFF(mdp[0x2000 / 4] = 0);
	OFF(mdp[0x2018 / 4] = 1);
	OFF(smmu[0xc08 / 4] = 0);                               /* translated */
	OFF(smmu[0xc08 / 4] = 2u << 16);                        /* fault */
	OFF((smmu[0x808 / 4] = 0, smmu[0] = 1u << 10));         /* unmatched streams fault */
	reset(0x5000, 2); smmu[0xc08 / 4] = 0; smmu[0] = 1; assert(init() == 1);        /* SMMU off */
	reset(0x5000, 2); assert(init() == 1); stuck = 1;
	assert(!sweet_so_flip(0xe0000000, 4608, 22, 14) && mdp[0x5014 / 4] == 0xa0000000 && slept <= 100);
	writes = 0; assert(!sweet_so_flip(0xe0000000, 4608, 22, 14) && !sweet_so_restore() && writes == 0);
	puts("SCANOUT-TEST OK");
	return 0;
}
