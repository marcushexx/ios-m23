/* Stand-in for XNU: records what the loader handed over at 0x90000000. */
	.globl _start
_start:
	mov	x19, #0x90000000
	ldr	x1, =0x4b4f584e55464b21		/* marker */
	mrs	x2, CurrentEL
	stp	x1, x0, [x19]
	mrs	x3, sctlr_el1
	stp	x2, x3, [x19, #16]
	adr	x4, _start
	str	x4, [x19, #32]
	mov	x5, #0			/* copy boot_args (736 bytes) to +0x100 */
1:	ldr	x6, [x0, x5]
	add	x7, x19, x5
	str	x6, [x7, #0x100]
	add	x5, x5, #8
	cmp	x5, #736
	b.lo	1b
2:	wfe
	b	2b
