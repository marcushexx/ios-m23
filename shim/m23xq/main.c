/*
 * Galaxy M23 (m23xq) XNU loader. The boot path that m23-probe verified on the
 * phone, plus ios-sweet's loader.c. No storage code is linked in unless it is built
 * with UFS_TEST_BLOCKS/UFS_TEST_CRC (ufs_test.c: read only), and
 * nothing resets the phone by itself: on failure the reason stays on screen.
 */
#include <stdint.h>
#include "../console.h"
#include "../loader.h"

#ifndef UFS_TEST_WAIT
#define UFS_TEST_WAIT 40
#endif
const char *ufs_test(const char *want, uint32_t want_blocks, uint32_t want_crc);

#define rsr(r) ({ uint64_t _v; __asm__ volatile("mrs %0, " r : "=r"(_v)); _v; })

static int is_lagoon(uintptr_t dtb)
{
	static const char want[] = "qcom,lagoon";
	const volatile uint8_t *d = (const volatile uint8_t *)dtb;
	if (!dtb || (dtb & 7) || *(volatile uint32_t *)dtb != 0xedfe0dd0U)
		return 0;
	uint32_t len = __builtin_bswap32(*(volatile uint32_t *)(dtb + 4));
	if (len > 0x200000)
		return 0;
	for (uint32_t i = 0; i + sizeof(want) <= len; i++) {
		uint32_t j = 0;
		while (j < sizeof(want) - 1 && d[i + j] == (uint8_t)want[j])
			j++;
		if (j == sizeof(want) - 1)
			return 1;
	}
	return 0;
}

static void __attribute__((noreturn)) stop(void)
{
	con_skip();
	con_str("STOPPED", "take a photo, then go to TWRP");
	for (;;)
		__asm__ volatile("wfe");
}

void exc_report(uint64_t slot, uint64_t lr)
{
	static int nested;
	if (nested++)
		for (;;)
			__asm__ volatile("wfe");
	con_clear(0xff900000U);
	con_str("LOADER", "EXCEPTION");
	con_hex("SLOT", slot);
	con_hex("ESR", rsr("esr_el1"));
	con_hex("ELR", rsr("elr_el1"));
	con_hex("FAR", rsr("far_el1"));
	con_hex("LR", lr);
	stop();
}

void probe_main(uint64_t dtb, uint64_t base)
{
	con_clear(0xff003050U);
	con_str("M23 XNU", "loader v2");
	con_skip();
	con_hex("LOADED", base);
	con_hex("DTB", dtb);
	if (((rsr("CurrentEL") >> 2) & 3) != 1) {
		con_str("ERROR", "not at EL1");
		stop();
	}
	if (!is_lagoon(dtb)) {
		con_str("ERROR", "not an SM7225 phone");
		stop();
	}
#ifdef UFS_TEST_CRC
	const char *why = ufs_test("recovery", UFS_TEST_BLOCKS, UFS_TEST_CRC);
	con_skip();
	con_str("UFS TEST", why ? why : "PASS: matches the backup");
	if (why)
		stop();
	con_str("NOW", "take a photo, XNU starts in 40 s");
	uint64_t t0 = rsr("cntvct_el0"), f = rsr("cntfrq_el0");
	while (rsr("cntvct_el0") - t0 < UFS_TEST_WAIT * f)
		__asm__ volatile("isb");
	con_skip();
#endif
	con_str("ERROR", loader_boot(dtb));	/* only returns on failure */
	stop();
}
