/* QEMU only: bring up the emulated UFS host as the phone's bootloader does, then enter stub.S's path.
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
	mov	x0, #(1 << 31)
	msr	hcr_el2, x0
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
