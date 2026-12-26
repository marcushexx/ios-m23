/* Host test of bsd/dev/sweet_nvt.c against a model of SE2 (SPI, FIFOs) and of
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
enum { GCC = 1, TLMM, SE };

static uint8_t ram[0x40000];            /* IC address space */
static uint32_t gcc[0x60000 / 4], tlmm[0x70000 / 4], se[0x1000 / 4];
static uint32_t txf[64], rxf[64];
static unsigned ntx, nrx, total, pos, violations, resets, boots, ticks, stall;
static uint8_t cmd0;
static uint32_t page;
static bool cs_low, duplex, active, running, corrupt;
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

static uint8_t ic_byte(uint8_t b)       /* one full-duplex byte */
{
	uint8_t out = 0xee;
	if (pos == 0) cmd0 = b;
	else if (cmd0 == 0xff) { if (pos == 1) page = b << 15 | (page & 0x7f80); else if (pos == 2) page = (page & 0x7f8000) | b << 7; else bad("long page", pos); }
	else {
		uint32_t a = page + (cmd0 & 0x7f) + pos - 1;
		if (cmd0 & 0x80) {
			if (a >= sizeof(ram)) bad("write outside RAM", a);
			else if (a == 0x3f0fe) { if (b == 0x69) { resets++; running = false; memset(ram, 0x5a, 0x30000); static const uint8_t id[] = {0x0c, 0, 0, 0x72, 0x66, 3}; memcpy(ram + 0x3f004, id, 6); } else bad("reset value", b); }
			else { ram[a] = b; if (a == 0x3f10d && b == 1) ic_boot(); }
		} else if (pos >= 2 && a - 1 < sizeof(ram)) out = ram[a - 1];
	}
	pos++;
	return out;
}

static void shift(void)                 /* move up to one FIFO word */
{
	if (!active || !ntx || (stall && rand() % stall)) return;
	if (duplex && nrx >= 16) { bad("RX FIFO overrun", nrx); return; }
	uint32_t w = txf[0], r = 0;
	memmove(txf, txf + 1, --ntx * 4);
	for (int j = 0; j < 4 && pos < total; j++) r |= (uint32_t)ic_byte(w >> 8 * j) << 8 * j;
	if (duplex) rxf[nrx++] = r;
	if (pos == total) { active = false; se[0x610 / 4] |= 1; if (ntx) bad("extra TX words", ntx); }
}

static uint32_t nvt_rd(vm_offset_t b, uint32_t o)
{
	if (b == GCC) return gcc[o / 4];
	if (b == TLMM) return tlmm[o / 4];
	shift();
	switch (o) {
	case 0x040: return active;
	case 0x068: return 0x0102;
	case 0xe24: case 0xe28: return 32u << 24 | 16u << 16;
	case 0x800: return ntx;
	case 0x804: return nrx;
	case 0x780: { if (!nrx) { bad("RX underrun", 0); return 0; } uint32_t r = rxf[0]; memmove(rxf, rxf + 1, --nrx * 4); return r; }
	}
	return se[o / 4];
}

static void nvt_wr(vm_offset_t b, uint32_t o, uint32_t v)
{
	if (b == GCC) { gcc[o / 4] = o == 0x213a8 ? v & ~1u : v; return; }
	if (b == TLMM) {
		unsigned pin = o >> 12;
		if (pin != 45 && pin != 46 && pin != 56 && pin != 57) bad("foreign pin", pin);
		tlmm[o / 4] = v;
		if (o == 57 * 0x1000 + 4) { bool low = !(v & 2); if (low == cs_low && !low && !boots) {} if (!low && active) bad("CS up during transfer", pos); if (low) pos = 0; cs_low = low; }
		return;
	}
	switch (o) {
	case 0x618: se[0x610 / 4] &= ~v; return;
	case 0x700: if (!active) { bad("TX while idle", v); return; } if (ntx >= 16) { bad("TX overrun", ntx); return; } txf[ntx++] = v; return;
	case 0x600: if (!cs_low) bad("command without CS", v); duplex = v >> 27 == 3; if (v >> 27 != 1 && !duplex) bad("opcode", v);
		total = se[0x26c / 4]; if (duplex && se[0x270 / 4] != total) bad("lengths differ", total); active = true; nrx = ntx = 0; return;
	case 0x604: active = false; ntx = 0; se[0x610 / 4] |= 32; return;
	}
	se[o / 4] = v;
}

static uint64_t nvt_deadline(unsigned ms) { return ticks + ms * 1000; }
static bool nvt_expired(uint64_t d) { return ++ticks > d; }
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
	nvt.gcc = GCC; nvt.tlmm = TLMM; nvt.se = SE; tlmm[(57 * 0x1000 + 4) / 4] = 2;
	gcc[(0x213a8 + 0x14) / 4] = 1; for (int i = 0; i < 8; i++) gcc[(0x213a8 + 0x1c) / 4 + i] = i == 2 ? 1 : 0x601; /* DFS, XO at level 2 */
	stall = 3; corrupt = true;
	nvt_bring_up();
	check("XO clock level selected", se[0x7c / 4] == 2);
	check("refused upload was retried", resets == 4 && boots == 2);
	check("all fingers up at the end", !down[0] && !down[1]);
	check("script complete", step == 46);
	check("no bus rule violations", violations == 0);
	d[8] = 0xff; d[10] = 0x7f; nvt.dead = false; check("bad section size refused", nvt_sections() == EINVAL);
	printf("%s\n", fails ? "FAILED" : "ALL OK");
	return fails != 0;
}
