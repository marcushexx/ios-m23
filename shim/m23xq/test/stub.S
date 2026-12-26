/* QEMU only: enter the probe at EL1 with x0 = the phone's real DTB, as the bootloader would. */
	.globl _start
_start:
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
