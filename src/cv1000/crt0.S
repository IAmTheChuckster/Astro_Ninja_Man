! CV1000-D power-on code. The board starts executing U4 at 0xA0000000.
! Register values are the CV1000-D bus/SDRAM/port configuration.
	.section .boot,"ax"
	.global _boot
_boot:
	mov.l	k_sr,r0
	ldc	r0,sr
	mova	regs16,r0		! table of {address, value} for 16-bit registers
	mov	r0,r1
1:	mov.l	@r1+,r2
	tst	r2,r2
	bt	2f
	mov.l	@r1+,r3
	bra	1b
	mov.w	r3,@r2
2:	mov.l	k_pedr,r1		! PE4 is driven high at power-on
	mov.b	@r1,r0
	or	#0x10,r0
	mov.b	r0,@r1

	mov.l	k_src,r1		! copy the program to RAM, uncached
	mov.l	k_dst,r2
	mov.l	k_end,r3
3:	mov.l	@r1+,r0
	mov.l	r0,@r2
	add	#4,r2
	cmp/hs	r3,r2
	bf	3b
	mov.l	k_bss,r2		! clear BSS, uncached
	mov.l	k_bssend,r3
	mov	#0,r0
4:	cmp/hs	r3,r2
	bt	5f
	mov.l	r0,@r2
	bra	4b
	add	#4,r2
5:	mov.l	k_ccr,r1		! flush the cache, enable it in write-back mode
	mov	#13,r0
	mov.l	r0,@r1
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	mov.l	k_stack,r15
	mov.l	k_vbr,r0
	ldc	r0,vbr
	mov.l	k_sr_run,r0		! register bank 0, interrupts still masked
	ldc	r0,sr
	nop
	mov.l	k_main,r0
	jmp	@r0
	nop

	.align 2
k_sr:		.long 0x700000F0
k_sr_run:	.long 0x400000F0
k_pedr:		.long 0xA4000128
k_src:		.long _rom_image + 0xA0000000
k_dst:		.long __ram_start + 0x20000000
k_end:		.long __data_end + 0x20000000
k_bss:		.long __bss_start + 0x20000000
k_bssend:	.long __bss_end + 0x20000000
k_ccr:		.long 0xFFFFFFEC
k_stack:	.long 0x8D000000
k_vbr:		.long 0x8C000000
k_main:		.long _main
	.align 2
regs16:
	.long 0xFFFFFF86,0xA500		! WTCSR: watchdog off
	.long 0xFFFFFF86,0xA507
	.long 0xFFFFFF84,0x5A00		! WTCNT
	.long 0xFFFFFF80,0x0112		! FRQCR: clock ratios
	.long 0xA4000010,0x2000		! ICR1: IRQ pins on falling edge
	.long 0xFFFFFF60,0xC008		! BCR1
	.long 0xFFFFFF62,0x39F0		! BCR2
	.long 0xFFFFFF64,0x9551		! WCR1
	.long 0xFFFFFF66,0xFDD7		! WCR2
	.long 0xFFFFFF68,0x543C		! MCR
	.long 0xFFFFFF72,0xA560		! RTCOR: refresh period
	.long 0xFFFFFF70,0xA500		! RTCNT
	.long 0xFFFFFF6E,0xA510		! RTCSR: refresh on
	.long 0xFFFFE880,0x0000		! SDRAM mode register
	.long 0xA4000104,0xAAAA		! PCCR: inputs
	.long 0xA4000106,0xAAAA		! PDCR: inputs
	.long 0xA4000114,0xAAAA		! PLCR: inputs
	.long 0xA4000110,0xA544		! PJCR: FPGA configuration pins
	.long 0xA4000108,0x1944		! PECR
	.long 0xA400010A,0x0009		! PFCR
	.long 0xA400010C,0x0000		! PGCR
	.long 0xA400010E,0x0000		! PHCR
	.long 0xA4000116,0x0000		! SCPCR
	.long 0xA4000016,0x0400		! IPRC: IRQ2 (vblank) level 4, others off
	.long 0

! ---- exception vectors, copied to RAM at VBR ----
	.section .vectors,"ax"
	.org 0x100
	bra	_fault
	nop
	.org 0x400
	bra	_fault
	nop
	.org 0x600
	sts.l	pr,@-r15		! r0-r7 are banked, C preserves r8-r14
	sts.l	mach,@-r15
	sts.l	macl,@-r15
	mov.l	k_irq,r0
	jsr	@r0
	nop
	lds.l	@r15+,macl
	lds.l	@r15+,mach
	lds.l	@r15+,pr
	rte
	nop
	.align 2
k_irq:	.long _irq_handler
_fault:	bra	_fault
	nop
