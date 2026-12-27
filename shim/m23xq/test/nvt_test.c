/* Host test of bsd/dev/sweet_nvt.c against a model of the four SPI pins and of
 * the touch IC (paged RAM, bootloader CRC gate, event buffer).
 *   nvt_test FIRMWARE.bin */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef ESTALE
#define ESTALE 116
#endif
#define ARM64_BOARD_CONFIG_SWEET 1
#define NVT_HOST_TEST 1
typedef uintptr_t vm_offset_t;
enum { TLMM = 1 };

static uint8_t ram[0x40000];            /* IC address space */
static uint32_t tlmm[0x70000 / 4];
static unsigned pos, bits, violations, resets, boots;
static uint8_t cmd0, in_sr, out_sr;
static uint32_t page;
static bool cs_low, clk, mosi, running, corrupt;
static const uint8_t *file;
static long fsize;
static int down[10], hx[10], hy[10], events;

static void bad(const char *s, unsigned v) { ++violations; printf("VIOLATION %s %#x\n", s, v); }
static uint32_t le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool match(uint32_t sram, uint32_t size, uint32_t bin)
{
	return !size || !memcmp(ram + sram, file + bin, size + 1);
}

/* The IC's bootloader: every section must be in RAM and the banks right. */
static void ic_boot(void)
{
	bool ok = (ram[0x3f30e] & 0x80) && ram[0x22d50] == 0xae && ram[0x22d60] == 0 && ram[0x3f310] == 0;
	ok &= !memcmp(ram + 0x3f128, file + 4, 3) && !memcmp(ram + 0x3f118, file + 8, 3) && !memcmp(ram + 0x3f100, file + 0x18, 4);
	ok &= !memcmp(ram + 0x3f12c, file + 16, 3) && !memcmp(ram + 0x3f130, file + 20, 3) && !memcmp(ram + 0x3f104, file + 0x1c, 4);
	ok &= match(le(file + 4), le(file + 8), le(file)) && match(le(file + 16), le(file + 20), le(file + 12));
	for (uint32_t p = 0x30; p < le(file); p += 16) ok &= match(le(file + p), le(file + p + 4), le(file + p + 8));
	for (int i = 0; i < (file[0x28] & 15); i++) { const uint8_t *o = file + le(file + 12) + 16 * i; ok &= match(le(o), le(o + 4), le(o + 8)); }
	if (corrupt) { corrupt = false; ok = false; }
	printf("IC: boot %s\n", ok ? "accepted" : "REFUSED");
	if (ok) {
		boots++; running = true; memset(ram + 0x22d00, 0, 0x50); ram[0x22d60] = 0xa3;
		static const uint8_t info[] = {0x12, 0xed, 16, 36, 1080 >> 8, 1080 & 255, 2408 >> 8, 2408 & 255};
		memcpy(ram + 0x22d78, info, sizeof(info)); ram[0x22d9a] = 0x42; ram[0x22d9b] = 0x72;
	}
}

static uint8_t next_out(void)           /* what the IC drives during byte pos */
{
	uint32_t a = page + (cmd0 & 0x7f) + pos - 2;
	return pos >= 2 && cmd0 != 0xff && !(cmd0 & 0x80) && a < sizeof(ram) ? ram[a] : 0xee;
}

static void ic_byte(uint8_t b)          /* one received byte */
{
	if (pos == 0) cmd0 = b;
	else if (cmd0 == 0xff) { if (pos == 1) page = b << 15 | (page & 0x7f80); else if (pos == 2) page = (page & 0x7f8000) | b << 7; else bad("long page", pos); }
	else {
		uint32_t a = page + (cmd0 & 0x7f) + pos - 1;
		if (cmd0 & 0x80) {
			if (a >= sizeof(ram)) bad("write outside RAM", a);
			else if (a == 0x3f0fe) { if (b == 0x69) { resets++; running = false; memset(ram, 0x5a, 0x30000); static const uint8_t id[] = {0x0c, 0, 0, 0x72, 0x66, 3}; memcpy(ram + 0x3f004, id, 6); } else bad("reset value", b); }
			else { ram[a] = b; if (a == 0x3f10d && b == 1) ic_boot(); }
		}
	}
	pos++;
}

static bool gpio_ok(unsigned pin, bool out)  /* GPIO function, direction, no pull */
{
	uint32_t c = tlmm[pin * 0x400];
	return !(c & 0x3f) && !!(c & 0x200) == out;
}

static uint32_t nvt_rd(vm_offset_t b, uint32_t o) { (void)b; return tlmm[o / 4]; }
static void nvt_wr(vm_offset_t b, uint32_t o, uint32_t v)
{
	unsigned pin = o >> 12;
	(void)b;
	if (pin != 45 && pin != 46 && pin != 56 && pin != 57) bad("foreign pin", pin);
	tlmm[o / 4] = v;
}
static bool nvt_in(unsigned pin)
{
	if (pin == 45) return cs_low && (out_sr & 0x80);
	return tlmm[pin * 0x400 + 1] >> 1 & 1;
}
/* Mode 0 slave: take MOSI on the rising edge, move MISO on the falling one. */
static void nvt_io(unsigned pin, bool v)
{
	nvt_wr(TLMM, pin * 0x1000 + 4, v ? 2 : 0);
	if (pin == 57) {
		if (v && cs_low && bits) bad("CS up inside a byte", bits);
		if (!v) { if (clk) bad("CS down with clock high", 0); if (!gpio_ok(57, true) || !gpio_ok(56, true) || !gpio_ok(46, true) || !gpio_ok(45, false)) bad("pins not set up", 0); pos = bits = 0; out_sr = 0xee; }
		cs_low = !v;
	} else if (pin == 46) { if (clk && cs_low) bad("MOSI moved while clock high", 0); mosi = v; }
	else if (pin == 56 && v != clk) {
		clk = v;
		if (!cs_low) return;
		if (v) { in_sr = in_sr << 1 | mosi; if (++bits == 8) { ic_byte(in_sr); } }
		else if (bits == 8) { bits = 0; out_sr = next_out(); }
		else out_sr <<= 1;
	}
}
static unsigned nvt_ms(void) { return 0; }
static void delay(int us) { (void)us; }

static void sweet_hid_touch(int f, int d, int x, int y) { events++; down[f] = d; hx[f] = x; hy[f] = y; }

static void put(int slot, int id, int st, int x, int y)
{
	uint8_t *p = ram + 0x22d00 + 6 * slot;
	p[0] = id << 3 | st; p[1] = x >> 4; p[2] = y >> 4; p[3] = (x & 15) << 4 | (y & 15);
}
static void seal(void) { uint8_t s = 0; for (int i = 0; i < 64; i++) s += ram[0x22d00 + i]; ram[0x22d40] = -s; }

static int fails, step;
static void check(const char *s, bool ok) { printf("%-46s %s\n", s, ok ? "OK" : "FAIL"); fails += !ok; }
static void nvt_sleep(unsigned ms);
#include "sweet_nvt.c"

/* The driver sleeps 8 ms between reports: play the script there. */
static void nvt_sleep(unsigned ms)
{
	if (ms != 8) return;
	switch (++step) {
	case 1: check("idle: no events", events == 0); put(0, 1, 1, 100, 200); put(1, 2, 2, 1079, 2407); seal(); break;
	case 2: check("two fingers down, exact position", down[0] && down[1] && hx[0] == 100 && hy[0] == 200 && hx[1] == 1079 && hy[1] == 2407 && events == 2); break;
	case 3: check("held fingers do not repeat", events == 2); put(0, 1, 2, 555, 1203); break; /* torn frame */
	case 4: check("bad checksum ignored", hx[0] == 100 && events == 2); seal(); break;
	case 5: check("move", hx[0] == 555 && hy[0] == 1203 && events == 3); memset(ram + 0x22d00, 0, 64); put(0, 2, 2, 1079, 2407); seal(); break;
	case 6: check("finger 1 up, finger 2 stays", !down[0] && down[1]); memset(ram + 0x22d00, 0xff, 65); break;
	case 31: check("dead link releases all fingers", !down[1]); memset(ram + 0x22d00, 0xfe, 65); break;
	case 32: check("no reload yet", boots == 1); break;
	case 45: check("firmware reloaded after IC reset", boots == 2); put(0, 1, 1, 10, 20); seal(); break;
	case 46: check("touch works after reload", down[0] && hx[0] == 10); nvt.dead = true; break;
	}
}

int main(int c, char **v)
{
	FILE *f = fopen(v[c - 1], "rb"); uint8_t *d = malloc(0x40000);
	fsize = fread(d, 1, 0x40000, f); file = d; nvt.fw = d; nvt.fw_size = fsize;
	nvt.tlmm = TLMM; tlmm[45 * 0x400] = tlmm[46 * 0x400] = tlmm[56 * 0x400] = 0x84; tlmm[57 * 0x400 + 1] = 2;
	corrupt = true;
	nvt_bring_up();
	check("refused upload was retried", resets == 4 && boots == 2);
	check("all fingers up at the end", !down[0] && !down[1]);
	check("script complete", step == 46);
	check("no bus rule violations", violations == 0);
	d[8] = 0xff; d[10] = 0x7f; nvt.dead = false; check("bad section size refused", nvt_sections() == EINVAL);
	printf("%s\n", fails ? "FAILED" : "ALL OK");
	return fails != 0;
}
