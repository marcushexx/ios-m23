/*
 * Read-only UFS test for the Galaxy M23, derived from ios-sweet's shim/ufs.c.
 *
 * Reuses the host the bootloader left running, finds one GPT partition on LUN 0,
 * reads all of it and compares its CRC-32 with a known backup. scsi() refuses
 * every opcode except TEST UNIT READY, READ CAPACITY and READ(10), and its
 * descriptors only ever say "no data" or "device to host".
 * MMU off: all memory is Device, so DMA needs no cache maintenance.
 */
#include <stdint.h>
#include "../console.h"

#ifndef UFS_BASE
#define UFS_BASE	0x01d84000UL	/* ufshc@1d84000, this phone's FDT */
#endif
#define REG_CAP		0x00
#define REG_VER		0x08
#define REG_IS		0x20
#define REG_IE		0x24
#define REG_HCS		0x30
#define REG_HCE		0x34
#define REG_UTRLBA	0x50
#define REG_UTRLBAU	0x54
#define REG_UTRLDBR	0x58
#define REG_UTRLCLR	0x5c
#define REG_UTRLRSR	0x60
#define BLOCK		4096u
#define CHUNK		64u		/* blocks per read: 256 KiB, one PRDT entry */

struct utrd { uint32_t dw0, dw1, dw2, dw3, ucdba, ucdbau, resp, prdt; };
struct ucd { uint8_t cmd[512], resp[512]; struct { uint32_t lo, hi, rsvd, dbc; } prdt[1]; };
static volatile struct utrd utrl[32] __attribute__((aligned(1024)));
static volatile struct ucd ucd __attribute__((aligned(1024)));
static volatile uint8_t data[CHUNK * BLOCK] __attribute__((aligned(4096)));

static uint32_t rd(uint32_t o) { return *(volatile uint32_t *)(UFS_BASE + o); }
static void wr(uint32_t o, uint32_t v) { *(volatile uint32_t *)(UFS_BASE + o) = v; }
static uint64_t ticks(void) { uint64_t t; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(t)); return t; }
static uint64_t hz(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f; }
static void zero(volatile void *p, unsigned n) { for (unsigned i = 0; i < n / 4; i++) ((volatile uint32_t *)p)[i] = 0; }
static uint32_t le32(const volatile uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* 0 = success, 1 = timeout, 2 = host error, 3 = no response, 4 = SCSI error, 9 = refused */
static uint32_t scsi(const uint8_t *cdb, unsigned n, uint32_t len)
{
	static uint8_t tag;
	if (cdb[0] != 0x00 && cdb[0] != 0x25 && cdb[0] != 0x28)
		return 9;
	zero(&utrl[0], sizeof(utrl[0]));
	zero(&ucd, sizeof(ucd));
	ucd.cmd[0] = 0x01;
	ucd.cmd[1] = len ? 0x40 : 0;		/* data in, or none */
	ucd.cmd[3] = ++tag;			/* LUN 0 */
	ucd.cmd[12] = len >> 24; ucd.cmd[13] = len >> 16; ucd.cmd[14] = len >> 8; ucd.cmd[15] = len;
	for (unsigned i = 0; i < n; i++)
		ucd.cmd[16 + i] = cdb[i];
	uint64_t pa = (uintptr_t)&ucd, buf = (uintptr_t)data;
	utrl[0].dw0 = 1u << 28 | (len ? 2u : 0) << 25 | 1u << 24;	/* device to host */
	utrl[0].dw2 = 0x0f;
	utrl[0].ucdba = (uint32_t)pa;
	utrl[0].ucdbau = (uint32_t)(pa >> 32);
	utrl[0].resp = 128u << 16 | 128u;
	if (len) {
		ucd.prdt[0].lo = (uint32_t)buf;
		ucd.prdt[0].hi = (uint32_t)(buf >> 32);
		ucd.prdt[0].dbc = len - 1;
		utrl[0].prdt = 256u << 16 | 1;
	}
	__asm__ volatile("dsb sy" ::: "memory");
	wr(REG_UTRLDBR, 1);
	for (uint64_t t0 = ticks(), lim = 5 * hz(); rd(REG_UTRLDBR) & 1;)
		if (ticks() - t0 > lim) {
			wr(REG_UTRLCLR, ~1u);
			return 1;
		}
	__asm__ volatile("dsb sy" ::: "memory");
	wr(REG_IS, rd(REG_IS));
	if (utrl[0].dw2 & 0xff)
		return 2;
	if (ucd.resp[0] != 0x21)
		return 3;
	return ucd.resp[6] || ucd.resp[7] ? 4 : 0;
}

static uint32_t read_blocks(uint32_t lba, uint32_t n)
{
	uint8_t cdb[10] = { 0x28, 0, lba >> 24, lba >> 16, lba >> 8, lba, 0, n >> 8, n, 0 };
	return n > CHUNK ? 9 : scsi(cdb, sizeof(cdb), n * BLOCK);
}

static uint32_t crc(uint32_t c, uint32_t len)
{
	const volatile uint64_t *p = (const volatile uint64_t *)data;
	for (uint32_t i = 0; i < len / 8; i++)
		__asm__(".arch_extension crc\n\tcrc32x %w0, %w0, %1" : "+r"(c) : "r"(p[i]));
	return c;
}

static int same(const volatile uint8_t *e, const char *s)
{
	unsigned i = 0;
	for (; s[i]; i++)
		if (e[56 + 2 * i] != (uint8_t)s[i] || e[57 + 2 * i])
			return 0;
	return !e[56 + 2 * i];
}

/* Returns 0 when the whole partition was read and matches, else the reason. */
const char *ufs_test(const char *want, uint32_t want_blocks, uint32_t want_crc)
{
	uint32_t cap = rd(REG_CAP), hce = rd(REG_HCE), hcs = rd(REG_HCS), rc = 0, first = 0, count = 0;
	con_hex2("UFS", "ver=", rd(REG_VER), "cap=", cap);
	con_hex2("UFS", "hce=", hce, "hcs=", hcs);
	if (!(hce & 1) || (hcs & 3) != 3)
		return "UFS host not ready";
	if (rd(REG_UTRLDBR))
		return "UFS requests outstanding";
	uint64_t list = (uintptr_t)utrl;
	if ((list >> 32) && !(cap & 1u << 24))
		return "UFS has no 64-bit DMA";
	wr(REG_IE, 0);
	wr(REG_UTRLRSR, 0);
	wr(REG_UTRLBA, (uint32_t)list);
	wr(REG_UTRLBAU, (uint32_t)(list >> 32));
	wr(REG_UTRLRSR, 1);
	/* No doorbell unless the host uses our list: the bootloader's could hold anything. */
	if (rd(REG_UTRLBA) != (uint32_t)list || rd(REG_UTRLBAU) != (uint32_t)(list >> 32) || !(rd(REG_UTRLRSR) & 1))
		return "UFS did not take our list";

	static const uint8_t tur[6] = { 0 }, cap10[10] = { 0x25 };
	for (int i = 0; i < 3 && (rc = scsi(tur, sizeof(tur), 0)); i++)
		;
	con_hex("UFS TUR", rc);
	if (rc)
		return "UFS does not answer";
	if (scsi(cap10, sizeof(cap10), 8))
		return "READ CAPACITY failed";
	con_hex2("UFS LUN0", "last=", __builtin_bswap32(le32(data)), "blk=", __builtin_bswap32(le32(data + 4)));
	if (__builtin_bswap32(le32(data + 4)) != BLOCK)
		return "unexpected block size";
	if (read_blocks(1, 1))
		return "GPT read failed";
	if (le32(data) != 0x20494645 || le32(data + 4) != 0x54524150)
		return "no GPT";
	uint32_t elba = le32(data + 72), nent = le32(data + 80);
	if (le32(data + 84) != 128 || !nent || nent > 128 || le32(data + 76))
		return "unsupported GPT";
	if (read_blocks(elba, (nent * 128 + BLOCK - 1) / BLOCK))
		return "GPT entries read failed";
	/* arrays, not pointers: nothing relocates this image */
	static const char show[4][9] = { "boot", "recovery", "super", "userdata" };
	for (uint32_t i = 0; i < nent; i++) {
		const volatile uint8_t *e = data + i * 128;
		uint32_t f = le32(e + 32), n = le32(e + 40) - f + 1;
		for (unsigned k = 0; k < 4; k++)
			if (same(e, show[k]))
				con_hex2(show[k], "lba=", f, "blocks=", n);
		if (same(e, want)) {
			first = f;
			count = n;
		}
	}
	if (!count)
		return "partition not found";
	if (count != want_blocks)
		return "partition size differs from the backup";

	/* Instruction cache on for the loop below; restored before the kernel starts. */
	uint64_t sctlr;
	__asm__ volatile("mrs %0, sctlr_el1; ic iallu; dsb sy; isb; msr sctlr_el1, %1; isb"
	    : "=&r"(sctlr) : "r"(({ uint64_t s; __asm__ volatile("mrs %0, sctlr_el1" : "=r"(s)); s | 1u << 12; })));
	uint32_t c = ~0u;
	uint64_t t0 = ticks();
	for (uint32_t done = 0; done < count && !rc;) {
		uint32_t n = count - done < CHUNK ? count - done : CHUNK;
		rc = read_blocks(first + done, n);
		c = crc(c, n * BLOCK);
		done += n;
	}
	uint64_t ms = (ticks() - t0) * 1000 / hz();
	__asm__ volatile("msr sctlr_el1, %0; isb" :: "r"(sctlr));
	if (rc)
		return "partition read failed";
	con_hex2("READ", "bytes=", count * BLOCK, "ms=", (uint32_t)ms);
	con_hex2("CRC32", "read=", ~c, "backup=", want_crc);
	return ~c == want_crc ? 0 : "data differs from the backup";
}
