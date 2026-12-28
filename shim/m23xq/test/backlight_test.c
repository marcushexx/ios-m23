/*
 * Host test for bsd/dev/sweet_backlight.c against a made-up KTZ8864B that follows the wires.
 *   gcc -Wall -Wextra -Werror backlight_test.c -DSRC='"<xnu>/bsd/dev/sweet_backlight.c"' && ./a.out
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ARM64_BOARD_CONFIG_SWEET 1
#define BL_HOST_TEST 1

static uint32_t cfg[2] = { 0x2c7, 0x2c7 }, arg = 1;
static uint8_t regs[256];
static int writes, absent;
static bool sda = true, scl = true, drive_low;
/* chip: bit count, shift register, bytes since start, register pointer */
static int bits = -1, nbyte, reading, hit;
static uint8_t shift, ptr;

static void
wires(bool d, bool c)
{
	if (scl && c && d != sda) {
		bits = d ? -1 : 0;              /* stop : start */
		nbyte = reading = hit = shift = 0;
		drive_low = false;
	} else if (!scl && c && bits >= 0) {
		if (bits < 8) shift = (uint8_t)(shift << 1 | (d && !drive_low));
		else if (reading && nbyte > 1 && d) hit = 0; /* master is done reading */
		bits++;
	} else if (scl && !c && bits >= 0) {
		drive_low = false;
		if (bits == 8) {
			if (nbyte == 0) { hit = !absent && shift >> 1 == 0x11; reading = shift & 1; }
			else if (hit && !reading && nbyte == 1) ptr = shift;
			else if (hit && !reading) { regs[ptr++] = shift; writes++; }
			drive_low = hit && (nbyte == 0 || !reading);
			nbyte++;
		} else {
			if (bits == 9) bits = 0;
			if (hit && reading && nbyte) drive_low = !(regs[ptr] >> (7 - bits) & 1);
		}
	}
	sda = d; scl = c;
}

static uint32_t
bl_rd(uint32_t off)
{
	return off & 4 ? (off >= 0x1000 ? scl : (sda && !drive_low)) : cfg[off / 0x1000];
}

static void
bl_wr(uint32_t off, uint32_t v)
{
	if (off & 4) { assert(v == 0); return; }        /* never driven high */
	cfg[off / 0x1000] = v;
	if ((v & 0x3c) == 0) wires(!(cfg[0] & 0x200), !(cfg[1] & 0x200));
}

static void delay(int us) { (void)us; }
static int PE_parse_boot_argn(const char *n, uint32_t *v, int s) { (void)n; (void)s; *v = arg; return 1; }
#include SRC

int
main(void)
{
	regs[2] = 0x6b; regs[4] = 3; regs[9] = 0x99;
	setbuf(stdout, NULL);
	arg = 0; assert(!sweet_bl_init() && cfg[0] == 0x2c7);
	arg = 1; regs[5] = 0xc2; regs[8] = 0;                /* not lit: left alone, pins put back */
	assert(!sweet_bl_init() && cfg[0] == 0x2c7 && cfg[1] == 0x2c7);
	regs[8] = 0xff; assert(!sweet_bl_init());        /* a bus that reads all ones */
	regs[8] = 0x13; absent = 1;
	assert(!sweet_bl_init());
	sweet_bl_off(); sweet_bl_level(1, 2); sweet_bl_on();
	assert(writes == 0);
	absent = 0;
	assert(sweet_bl_init() && writes == 0 && bl_brt == 0xc2 && bl_en == 0x13);
	sweet_bl_level(1, 2); assert(regs[5] == 0x61);
	sweet_bl_level(0, 2); assert(regs[5] == 1);
	sweet_bl_off(); assert(regs[8] == 0);
	sweet_bl_on(); assert(regs[8] == 0x13 && regs[5] == 0xc2);
	assert(regs[2] == 0x6b && regs[4] == 3 && regs[9] == 0x99 && writes == 5);
	puts("backlight_test: ok");
	return 0;
}
