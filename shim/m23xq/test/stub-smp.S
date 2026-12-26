/* QEMU only, several cores: CPU_ON from EL1 is trapped and the new core enters at EL1, as on the phone.
 * Cores must sit at MPIDR 0x000, 0x100, ...: QEMU puts CPU n at Aff1 = n / 16, hence -smp 81 for six.
 * Otherwise as stub-ufs.S: bring up the emulated UFS host as the phone's bootloader does, then enter stub.S's path.
 * PCI device 1, ECAM at 0x3f000000 (highmem-ecam=off), BAR0 at 0x10000000. HOSTOFF leaves the host disabled. */
	.globl _start
_start:
	ldr	x1, =0x3f008000
	mov	w2, #0x10000000
	str	w2, [x1, #0x10]
	str	wzr, [x1, #0x14]
	ldr	w2, [x1, #4]
	orr	w2, w2, #6		/* memory space, bus master */
	str	w2, [x1, #4]
	dsb	sy
#ifndef HOSTOFF
	mov	x3, #0x10000000
	mov	w2, #1
	str	w2, [x3, #0x34]		/* HCE */
1:	ldr	w2, [x3, #0x34]
	tbz	w2, #0, 1b
	str	wzr, [x3, #0x94]
	str	wzr, [x3, #0x98]
	str	wzr, [x3, #0x9c]
	mov	w2, #0x16		/* DME_LINK_STARTUP */
	str	w2, [x3, #0x90]
	mov	w4, #0x1000000
2:	ldr	w2, [x3, #0x30]		/* wait for device present */
	subs	w4, w4, #1
	b.eq	3f
	tbz	w2, #0, 2b
3:	ldr	w2, [x3, #0x20]
	str	w2, [x3, #0x20]
#endif
	adr	x0, vectors
	msr	vbar_el2, x0
	mov	x0, #(1 << 31)
	orr	x0, x0, #(1 << 19)	/* RW, TSC: trap SMC as a hypervisor does */
	msr	hcr_el2, x0
	isb
	mov	x0, #3
	msr	cnthctl_el2, x0
	msr	cntvoff_el2, xzr
	mrs	x0, midr_el1
	msr	vpidr_el2, x0
	mrs	x0, mpidr_el1
	msr	vmpidr_el2, x0
	mov	x0, #0x3c5
	msr	spsr_el2, x0
	ldr	x1, =0x48080000
	msr	elr_el2, x1
	ldr	x0, =0x4a000000
	eret
	.ltorg

	.balign 0x800
vectors:
	.org	vectors + 0x400			/* lower EL, AArch64, synchronous */
	mrs	x16, esr_el2
	lsr	x16, x16, #26
	cmp	x16, #0x17			/* SMC64 */
	b.ne	.
	mrs	x16, elr_el2			/* a trapped SMC returns to itself */
	add	x16, x16, #4
	msr	elr_el2, x16
	ldr	x16, =0xc4000003
	cmp	x0, x16
	b.ne	4f
	adr	x16, slots
	and	x17, x1, #0xff00		/* 16 bytes per Aff1 */
	add	x16, x16, x17, lsr #4
	stp	x2, x3, [x16]
	dsb	sy
	adr	x2, secondary
4:	.inst	0xd4000003	/* smc #0 */
	eret
	.org	vectors + 0x800

secondary:
	adr	x0, vectors
	msr	vbar_el2, x0
	mov	x0, #(1 << 31)
	orr	x0, x0, #(1 << 19)
	msr	hcr_el2, x0
	mov	x0, #3
	msr	cnthctl_el2, x0
	msr	cntvoff_el2, xzr
	mrs	x0, midr_el1
	msr	vpidr_el2, x0
	mrs	x1, mpidr_el1
	msr	vmpidr_el2, x1
	mov	x0, #0x3c5
	msr	spsr_el2, x0
	adr	x2, slots
	and	x1, x1, #0xff00
	add	x2, x2, x1, lsr #4
	ldp	x3, x0, [x2]
	msr	elr_el2, x3
	isb
	eret
	.ltorg
	.balign 16
slots:	.fill	32, 8, 0
