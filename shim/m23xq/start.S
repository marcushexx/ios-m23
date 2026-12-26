/* M23 (m23xq, SM7225) bare-metal probe entry. Based on ios-sweet's shim (MIT).
 * Entered by the bootloader like a Linux Image: MMU off, x0 = DTB. */
	.section .text.head, "ax"
	.globl _head
_head:
	b	_start
	.long	0
	.quad	0x80000			/* text_offset, same as the stock kernel */
	.quad	_end			/* image_size (linked at 0) */
	.quad	0xa			/* LE, 4K, place anywhere */
	.quad	0, 0, 0
	.ascii	"ARM\x64"
	.long	0

	.text
_start:
	msr	daifset, #0xf
	mov	x19, x0
	msr	spsel, #1
	adrp	x1, _stack_top
	add	x1, x1, :lo12:_stack_top
	mov	sp, x1
	adrp	x1, vectors
	add	x1, x1, :lo12:vectors
	mrs	x2, CurrentEL
	cmp	x2, #(2 << 2)
	b.eq	1f
	msr	vbar_el1, x1
	b	2f
1:	msr	vbar_el2, x1
2:	isb
	adrp	x1, _bss_start
	add	x1, x1, :lo12:_bss_start
	adrp	x2, _bss_end
	add	x2, x2, :lo12:_bss_end
3:	cmp	x1, x2
	b.hs	4f
	str	xzr, [x1], #8
	b	3b
4:	mov	x0, x19
	adr	x1, _head
	bl	probe_main
5:	wfe
	b	5b

/* Every exception is fatal: report it and stop. */
.macro vent slot
	.balign	0x80
	mov	x0, #\slot
	mov	x1, x30
	b	exc_entry
.endm
	.balign	0x800
vectors:
	.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
	vent \n
	.endr
exc_entry:
	adrp	x2, _stack_top
	add	x2, x2, :lo12:_stack_top
	mov	sp, x2
	bl	exc_report
6:	wfe
	b	6b
