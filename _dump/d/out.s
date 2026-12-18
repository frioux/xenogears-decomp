	.file	1 "/xenogears-decomp/build/src/slus_006.64/system/temp2.c.i"

 # -G value = 8, Cpu = 3000, ISA = 1
 # GNU C version cygnus-2.7.2-970404 (mips-linux-gnu) compiled by GNU C version 9.4.0.
 # options passed:  -mips1 -mcpu=3000 -w -funsigned-char -fpeephole
 # -ffunction-cse -fpcc-struct-return -fcommon -fverbose-asm -msoft-float
 # -mgas -fgnu-linker -O2 -G8
 # options enabled:  -fdefer-pop -fomit-frame-pointer -fcse-follow-jumps
 # -fcse-skip-blocks -fexpensive-optimizations -fthread-jumps
 # -fstrength-reduce -fpeephole -fforce-mem -ffunction-cse -finline
 # -fkeep-static-consts -fcaller-saves -fpcc-struct-return -fdelayed-branch
 # -frerun-cse-after-loop -fschedule-insns -fschedule-insns2 -fcommon
 # -fverbose-asm -fgnu-linker -mgas -mgpOPT -mgpopt -msoft-float -mcpu=3000
 # -mips1

gcc2_compiled.:
__gnu_compiled_c:
	.text
	.align	2
	.globl	SpriteAnimScriptRun
	.align	2
	.globl	GfxResetWorkLists
	.align	2
	.globl	GfxAllocateWorkBuffers
	.align	2
	.globl	GfxFreeWorkBuffers
	.align	2
	.globl	GfxSetCurrentOT
	.align	2
	.globl	GfxSetBaseMatrix
	.align	2
	.globl	GfxFlushImageList
	.align	2
	.globl	GfxSetRenderContext
	.align	2
	.globl	GfxQueueSpriteTileData
	.align	2
	.globl	GfxQueueImageTransfer
	.align	2
	.globl	SpriteSetTaskHandler
	.align	2
	.globl	SpriteDrawProjected
	.align	2
	.globl	SpriteDrawTile
	.align	2
	.globl	SpriteTaskNoOp
	.align	2
	.globl	SpriteDrawModelParts
	.align	2
	.globl	SpriteDrawLitModelParts
	.align	2
	.globl	SpriteDrawModelPartsInBaseMatrix
	.align	2
	.globl	ResourceHelperGetTexCoords
	.align	2
	.globl	func_800263E4
	.align	2
	.globl	ResourceHelperBuildSprites
	.align	2
	.globl	ResourceHelperNoOp

	.comm	g_GfxImageList,8

	.comm	g_GfxWorkBufferSize,4

	.comm	g_GfxSpriteTileListHeads,4

	.comm	D_80059304,4

	.comm	g_GfxWorkBuffers,4

	.comm	g_GfxCurContext,4

	.comm	g_GfxCurWorkBufferEnd,4

	.comm	g_GfxCurWorkBuffer,4

	.comm	g_GfxCurWorkBufferBase,4

	.extern	g_GfxLightSourceMatrix, 32
	.extern	g_GfxColorMatrix, 32
	.extern	g_GfxOTDepthShift, 4
	.extern	D_800C3664, 1
	.extern	g_GfxBaseMatrix, 32
	.extern	g_GfxCurOT, 4
	.extern	g_GfxWorkBuffer2, 4
	.extern	g_GfxWorkListCapacity, 4
	.extern	g_GfxSpritesUseBaseMatrix, 1
	.extern	g_WorkListCurTimer, 4
	.extern	g_IsBattle, 1

	.text
	.text
	.ent	SpriteAnimScriptRun
SpriteAnimScriptRun:
	.frame	$sp,40,$31		# vars= 0, regs= 5/0, args= 16, extra= 0
	.mask	0x800f0000,-8
	.fmask	0x00000000,0
	lbu	$2,g_IsBattle
	subu	$sp,$sp,40
	sw	$17,20($sp)
	move	$17,$4
	sw	$31,32($sp)
	sw	$19,28($sp)
	sw	$18,24($sp)
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L3
	sw	$16,16($sp)
	.set	macro
	.set	reorder

	jal	func_800C11CC
	j	$L1
$L3:
	lh	$2,158($17)
	#nop
	bne	$2,$0,$L1
	lw	$2,100($17)
	#nop
	lbu	$18,0($2)
	addu	$16,$2,1
	andi	$3,$18,0x00ff
	sltu	$2,$3,128
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L5
	sltu	$2,$3,16
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L6
	sw	$16,100($17)
	.set	macro
	.set	reorder

	lhu	$5,52($17)
	move	$4,$17
	.set	noreorder
	.set	nomacro
	j	$L59
	addu	$5,$5,1
	.set	macro
	.set	reorder

$L6:
	sltu	$2,$3,32
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L8
	li	$2,-131072			# 0xfffe0000
	.set	macro
	.set	reorder

	ori	$2,$2,0x07ff
	lw	$3,168($17)
	move	$4,$17
	and	$2,$3,$2
	srl	$3,$3,11
	andi	$3,$3,0x003f
	addu	$3,$3,1
	andi	$3,$3,0x003f
	sll	$3,$3,11
	or	$2,$2,$3
	.set	noreorder
	.set	nomacro
	jal	SpriteSetFrameFromAnimIndex
	sw	$2,168($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L67
	andi	$2,$18,0x000f
	.set	macro
	.set	reorder

$L8:
	sltu	$2,$3,48
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L7
	move	$4,$17
	.set	macro
	.set	reorder

	lhu	$5,52($17)
	#nop
	addu	$5,$5,-1
$L59:
	jal	SpriteAnimFrameListSetFrame
	andi	$2,$18,0x000f
$L67:
	addu	$19,$2,1
$L7:
	sltu	$2,$18,64
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L11
	andi	$2,$18,0x000f
	.set	macro
	.set	reorder

	addu	$19,$2,1
$L11:
	lw	$2,172($17)
	#nop
	srl	$2,$2,7
	andi	$2,$2,0x0fff
	mult	$19,$2
	mflo	$2
	#nop
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$2,$L70
	sra	$19,$2,8
	.set	macro
	.set	reorder

	addu	$2,$2,255
	sra	$19,$2,8
$L70:
	.set	noreorder
	.set	nomacro
	bne	$19,$0,$L71
	li	$6,-264306688			# 0xf03f0000
	.set	macro
	.set	reorder

	li	$19,1			# 0x00000001
$L71:
	ori	$6,$6,0xffff
	lw	$2,168($17)
	lhu	$3,158($17)
	and	$5,$2,$6
	srl	$2,$2,22
	andi	$2,$2,0x003f
	addu	$2,$2,1
	andi	$2,$2,0x003f
	sll	$4,$2,22
	or	$5,$5,$4
	addu	$3,$3,$19
	sh	$3,158($17)
	.set	noreorder
	.set	nomacro
	bne	$2,$0,$L1
	sw	$5,168($17)
	.set	macro
	.set	reorder

	and	$3,$5,$6
	srl	$2,$5,22
	andi	$2,$2,0x003f
	addu	$2,$2,-1
	andi	$2,$2,0x003f
	.set	noreorder
	.set	nomacro
	j	$L61
	sll	$2,$2,22
	.set	macro
	.set	reorder

$L5:
	addu	$3,$3,-128
	sltu	$2,$3,123
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L57
	lui	$2,%hi($L58) # high
	.set	macro
	.set	reorder

	addiu	$2,$2,%lo($L58) # low
	sll	$3,$3,2
	addu	$3,$3,$2
	lw	$2,0($3)
	#nop
	j	$2
	.rdata
	.align	3
$L58:
	.word	$L37
	.word	$L46
	.word	$L44
	.word	$L57
	.word	$L57
	.word	$L27
	.word	$L32
	.word	$L34
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L25
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L40
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L52
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L16
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L56
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L30
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L51
	.word	$L26
	.word	$L57
	.word	$L49
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L57
	.word	$L28
	.text
$L16:
	lb	$2,1($16)
	lbu	$3,0($16)
	sll	$2,$2,8
	or	$6,$3,$2
	sra	$3,$6,11
	andi	$3,$3,0x000f
	lw	$2,172($17)
	addu	$16,$3,1
	srl	$2,$2,7
	andi	$2,$2,0x0fff
	mult	$16,$2
	mflo	$3
	#nop
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$3,$L17
	andi	$7,$6,0x01ff
	.set	macro
	.set	reorder

	addu	$3,$3,255
$L17:
	sra	$16,$3,8
	bne	$16,$0,$L18
	li	$16,1			# 0x00000001
$L18:
	lw	$2,60($17)
	li	$3,1			# 0x00000001
	andi	$2,$2,0x0003
	beq	$2,$3,$L19
	lhu	$2,158($17)
	lw	$3,100($17)
	.set	noreorder
	.set	nomacro
	j	$L62
	sh	$7,52($17)
	.set	macro
	.set	reorder

$L19:
	.set	noreorder
	.set	nomacro
	bgez	$6,$L72
	li	$5,-9			# 0xfffffff7
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	beq	$7,$0,$L73
	sra	$2,$6,6
	.set	macro
	.set	reorder

	lw	$2,96($17)
	#nop
	addu	$2,$7,$2
	lbu	$7,-1($2)
	li	$5,-9			# 0xfffffff7
$L72:
	sra	$2,$6,6
$L73:
	andi	$2,$2,0x0008
	lw	$4,172($17)
	lw	$3,60($17)
	and	$4,$4,$5
	or	$4,$4,$2
	and	$5,$3,$5
	srl	$2,$4,3
	andi	$2,$2,0x0001
	srl	$3,$4,2
	andi	$3,$3,0x0001
	xor	$2,$2,$3
	sll	$2,$2,3
	or	$5,$5,$2
	sra	$2,$6,10
	andi	$2,$2,0x0001
	sw	$4,172($17)
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L23
	sw	$5,60($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L63
	ori	$2,$5,0x0010
	.set	macro
	.set	reorder

$L23:
	li	$2,-17			# 0xffffffef
	and	$2,$5,$2
$L63:
	sw	$2,60($17)
	move	$4,$17
	.set	noreorder
	.set	nomacro
	jal	SpriteAnimFrameListSetFrame
	move	$5,$7
	.set	macro
	.set	reorder

	lhu	$2,158($17)
	lw	$3,100($17)
$L62:
	addu	$2,$2,$16
	addu	$3,$3,3
	sh	$2,158($17)
	.set	noreorder
	.set	nomacro
	j	$L1
	sw	$3,100($17)
	.set	macro
	.set	reorder

$L25:
	.set	noreorder
	.set	nomacro
	j	$L1
	sw	$0,100($17)
	.set	macro
	.set	reorder

$L26:
	move	$4,$17
	lw	$5,100($17)
	lbu	$2,1($16)
	lbu	$16,0($16)
	addu	$5,$5,3
	sll	$2,$2,24
	sra	$2,$2,16
	.set	noreorder
	.set	nomacro
	jal	AnimScriptStackPushU24
	addu	$16,$16,$2
	.set	macro
	.set	reorder

	sll	$16,$16,16
	lw	$2,100($17)
	sra	$16,$16,16
	addu	$2,$2,$16
	.set	noreorder
	.set	nomacro
	j	$L3
	sw	$2,100($17)
	.set	macro
	.set	reorder

$L27:
	.set	noreorder
	.set	nomacro
	jal	AnimScriptStackPopU24
	move	$4,$17
	.set	macro
	.set	reorder

	lw	$3,100($17)
	li	$4,-16777216			# 0xff000000
	and	$3,$3,$4
	or	$3,$3,$2
	.set	noreorder
	.set	nomacro
	j	$L3
	sw	$3,100($17)
	.set	macro
	.set	reorder

$L28:
	move	$4,$17
	.set	noreorder
	.set	nomacro
	jal	AnimScriptResolveVariablePointer
	move	$5,$16
	.set	macro
	.set	reorder

	lbu	$2,0($2)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L69
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
	.set	macro
	.set	reorder

	lbu	$2,2($16)
	lbu	$4,1($16)
	j	$L64
$L30:
	lbu	$2,1($16)
	lbu	$3,0($16)
	sll	$2,$2,24
	sra	$2,$2,16
	or	$2,$2,$3
	lw	$3,100($17)
	lw	$5,104($17)
	addu	$3,$3,$2
	.set	noreorder
	.set	nomacro
	beq	$5,$0,$L3
	sw	$3,100($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	$31,$5
	move	$4,$17
	.set	macro
	.set	reorder

	j	$L3
$L32:
	lw	$2,16($17)
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$2,$L69
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L68
	li	$2,1			# 0x00000001
	.set	macro
	.set	reorder

$L34:
	lh	$2,6($17)
	lh	$3,132($17)
	#nop
	slt	$2,$2,$3
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L15
	li	$2,1			# 0x00000001
	.set	macro
	.set	reorder

$L68:
	.set	noreorder
	.set	nomacro
	j	$L1
	sh	$2,158($17)
	.set	macro
	.set	reorder

$L37:
	li	$16,-805371904			# 0xcfff0000
$L74:
	ori	$16,$16,0xffff
	lw	$2,168($17)
	lw	$3,104($17)
	and	$2,$2,$16
	.set	noreorder
	.set	nomacro
	beq	$3,$0,$L38
	sw	$2,168($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	$31,$3
	move	$4,$17
	.set	macro
	.set	reorder

	j	$L1
$L38:
	lb	$5,176($17)
	#nop
	bltz	$5,$L39
	.set	noreorder
	.set	nomacro
	jal	SpritePlayAnimation
	move	$4,$17
	.set	macro
	.set	reorder

$L39:
	lw	$2,168($17)
	#nop
	and	$2,$2,$16
	.set	noreorder
	.set	nomacro
	j	$L1
	sw	$2,168($17)
	.set	macro
	.set	reorder

$L40:
	lw	$4,112($17)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$4,$0,$L15
	li	$2,1			# 0x00000001
	.set	macro
	.set	reorder

	sh	$2,158($17)
	lb	$3,175($4)
	lb	$2,141($17)
	#nop
	.set	noreorder
	.set	nomacro
	bne	$3,$2,$L69
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
	.set	macro
	.set	reorder

	lw	$2,168($4)
	li	$3,2			# 0x00000002
	srl	$2,$2,28
	andi	$2,$2,0x0003
	.set	noreorder
	.set	nomacro
	beq	$2,$3,$L1
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L75
	addiu	$2,$2,%lo(g_AnimScriptCommandLengths) # low
	.set	macro
	.set	reorder

$L44:
	lw	$2,104($17)
	#nop
	beq	$2,$0,$L45
	.set	noreorder
	.set	nomacro
	jal	$31,$2
	move	$4,$17
	.set	macro
	.set	reorder

$L45:
	lb	$5,175($17)
	lw	$16,16($17)
	.set	noreorder
	.set	nomacro
	jal	SpritePlayAnimation
	move	$4,$17
	.set	macro
	.set	reorder

	move	$4,$17
	sw	$16,16($4)
	.set	noreorder
	.set	nomacro
	jal	SpriteAnimScriptRun
	sh	$0,158($4)
	.set	macro
	.set	reorder

	j	$L1
$L46:
	lb	$3,175($17)
	li	$2,63			# 0x0000003f
	.set	noreorder
	.set	nomacro
	beq	$3,$2,$L74
	li	$16,-805371904			# 0xcfff0000
	.set	macro
	.set	reorder

	lw	$2,104($17)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L48
	sh	$0,158($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	$31,$2
	move	$4,$17
	.set	macro
	.set	reorder

$L48:
	li	$2,-805371904			# 0xcfff0000
	lw	$3,168($17)
	ori	$2,$2,0xffff
	and	$3,$3,$2
	li	$2,268435456			# 0x10000000
$L61:
	or	$3,$3,$2
	.set	noreorder
	.set	nomacro
	j	$L1
	sw	$3,168($17)
	.set	macro
	.set	reorder

$L49:
	.set	noreorder
	.set	nomacro
	jal	AnimScriptStackPopU8
	move	$4,$17
	.set	macro
	.set	reorder

	move	$5,$2
	andi	$2,$5,0x00ff
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L15
	addu	$5,$5,-1
	.set	macro
	.set	reorder

	move	$4,$17
	.set	noreorder
	.set	nomacro
	jal	AnimScriptStackPushU8
	andi	$5,$5,0x00ff
	.set	macro
	.set	reorder

$L51:
	lbu	$2,1($16)
	lbu	$4,0($16)
$L64:
	lw	$3,100($17)
	sll	$2,$2,24
	sra	$2,$2,16
	or	$2,$2,$4
	addu	$3,$3,$2
	.set	noreorder
	.set	nomacro
	j	$L3
	sw	$3,100($17)
	.set	macro
	.set	reorder

$L52:
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
	addiu	$2,$2,%lo(g_AnimScriptCommandLengths) # low
	addu	$2,$18,$2
	lbu	$3,0($2)
	lw	$2,100($17)
	#nop
	addu	$2,$2,$3
	sw	$2,100($17)
	lbu	$3,0($16)
	#nop
	andi	$2,$3,0x0080
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L53
	andi	$2,$3,0x007f
	.set	macro
	.set	reorder

	lhu	$3,158($17)
	addu	$2,$2,1
	sw	$2,g_WorkListCurTimer
	addu	$3,$3,1
	.set	noreorder
	.set	nomacro
	j	$L1
	sh	$3,158($17)
	.set	macro
	.set	reorder

$L53:
	lbu	$3,0($16)
	lw	$2,172($17)
	addu	$3,$3,2
	srl	$2,$2,7
	andi	$2,$2,0x0fff
	mult	$3,$2
	mflo	$3
	#nop
	#nop
	bgez	$3,$L54
	addu	$3,$3,255
$L54:
	sra	$3,$3,8
	bne	$3,$0,$L55
	li	$3,1			# 0x00000001
$L55:
	lhu	$2,158($17)
	#nop
	addu	$2,$2,$3
	.set	noreorder
	.set	nomacro
	j	$L1
	sh	$2,158($17)
	.set	macro
	.set	reorder

$L56:
	move	$4,$17
	.set	noreorder
	.set	nomacro
	jal	AnimScriptResolveVariablePointer
	addu	$5,$16,1
	.set	macro
	.set	reorder

	move	$4,$17
	lbu	$5,0($16)
	.set	noreorder
	.set	nomacro
	j	$L66
	move	$6,$2
	.set	macro
	.set	reorder

$L57:
	move	$4,$17
	move	$5,$18
	move	$6,$16
$L66:
	jal	func_8001FBE4
$L15:
	lui	$2,%hi(g_AnimScriptCommandLengths) # high
$L69:
	addiu	$2,$2,%lo(g_AnimScriptCommandLengths) # low
$L75:
	addu	$2,$18,$2
	lbu	$3,0($2)
	lw	$2,100($17)
	#nop
	addu	$2,$2,$3
	.set	noreorder
	.set	nomacro
	j	$L3
	sw	$2,100($17)
	.set	macro
	.set	reorder

$L1:
	lw	$31,32($sp)
	lw	$19,28($sp)
	lw	$18,24($sp)
	lw	$17,20($sp)
	lw	$16,16($sp)
	addu	$sp,$sp,40
	j	$31
	.end	SpriteAnimScriptRun
	.text
	.ent	GfxResetWorkLists
GfxResetWorkLists:
	.frame	$sp,24,$31		# vars= 0, regs= 1/0, args= 16, extra= 0
	.mask	0x80000000,-8
	.fmask	0x00000000,0
	subu	$sp,$sp,24
	li	$2,8192			# 0x00002000
	sw	$31,16($sp)
	sb	$0,g_IsBattle
	sb	$0,g_GfxSpritesUseBaseMatrix
	sw	$2,g_GfxWorkListCapacity
	jal	WorkListsReset
	jal	SpriteAnimFrameListReset
	lw	$31,16($sp)
	addu	$sp,$sp,24
	j	$31
	.end	GfxResetWorkLists
	.text
	.ent	GfxAllocateWorkBuffers
GfxAllocateWorkBuffers:
	.frame	$sp,24,$31		# vars= 0, regs= 2/0, args= 16, extra= 0
	.mask	0x80010000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,24
	sw	$16,16($sp)
	move	$16,$4
	sw	$31,20($sp)
	sw	$16,g_GfxWorkBufferSize
	.set	noreorder
	.set	nomacro
	jal	HeapAlloc
	sll	$4,$16,1
	.set	macro
	.set	reorder

	sw	$2,g_GfxWorkBuffers
	addu	$2,$2,$16
	sw	$2,g_GfxWorkBuffer2
	sw	$0,D_80059304
	sw	$0,g_GfxSpriteTileListHeads
	sw	$0,g_GfxImageList
	jal	SpriteAnimFrameListReset
	lw	$31,20($sp)
	lw	$16,16($sp)
	addu	$sp,$sp,24
	j	$31
	.end	GfxAllocateWorkBuffers
	.text
	.ent	GfxFreeWorkBuffers
GfxFreeWorkBuffers:
	.frame	$sp,24,$31		# vars= 0, regs= 1/0, args= 16, extra= 0
	.mask	0x80000000,-8
	.fmask	0x00000000,0
	lw	$4,g_GfxWorkBuffers
	subu	$sp,$sp,24
	sw	$31,16($sp)
	jal	HeapFree
	jal	SpriteAnimFrameListClear
	lw	$31,16($sp)
	addu	$sp,$sp,24
	j	$31
	.end	GfxFreeWorkBuffers
	.text
	.ent	GfxSetCurrentOT
GfxSetCurrentOT:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	sw	$4,g_GfxCurOT
	j	$31
	.end	GfxSetCurrentOT
	.text
	.ent	GfxSetBaseMatrix
GfxSetBaseMatrix:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	lui	$2,%hi(g_GfxBaseMatrix) # high
	addiu	$7,$2,%lo(g_GfxBaseMatrix)
	lw	$3,0($4)
	lw	$5,4($4)
	lw	$6,8($4)
	sw	$3,0($7)
	sw	$5,4($7)
	sw	$6,8($7)
	lw	$3,12($4)
	lw	$5,16($4)
	lw	$6,20($4)
	sw	$3,12($7)
	sw	$5,16($7)
	sw	$6,20($7)
	lw	$3,24($4)
	lw	$5,28($4)
	sw	$3,24($7)
	sw	$5,28($7)
	j	$31
	.end	GfxSetBaseMatrix
	.text
	.ent	GfxFlushImageList
GfxFlushImageList:
	.frame	$sp,24,$31		# vars= 0, regs= 2/0, args= 16, extra= 0
	.mask	0x80010000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,24
	lw	$2,g_GfxCurContext
	la	$3,g_GfxImageList
	sw	$31,20($sp)
	sw	$16,16($sp)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$16,0($2)
	#nop
	beq	$16,$0,$L83
$L85:
	lw	$5,8($16)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$5,$0,$L86
	move	$4,$16
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	LoadImage
	move	$4,$16
	.set	macro
	.set	reorder

	j	$L84
$L86:
	move	$5,$0
	move	$6,$5
	.set	noreorder
	.set	nomacro
	jal	ClearImage
	move	$7,$5
	.set	macro
	.set	reorder

$L84:
	lw	$16,12($16)
	#nop
	bne	$16,$0,$L85
$L83:
	lw	$2,g_GfxCurContext
	la	$3,g_GfxImageList
	sll	$2,$2,2
	addu	$2,$2,$3
	sw	$0,0($2)
	lw	$31,20($sp)
	lw	$16,16($sp)
	addu	$sp,$sp,24
	j	$31
	.end	GfxFlushImageList
	.text
	.ent	GfxSetRenderContext
GfxSetRenderContext:
	.frame	$sp,32,$31		# vars= 0, regs= 3/0, args= 16, extra= 0
	.mask	0x80030000,-8
	.fmask	0x00000000,0
	subu	$sp,$sp,32
	sw	$17,20($sp)
	move	$17,$4
	sll	$3,$17,2
	la	$2,g_GfxSpriteTileListHeads
	addu	$2,$3,$2
	sw	$31,24($sp)
	sw	$16,16($sp)
	lw	$16,0($2)
	la	$2,g_GfxWorkBuffers
	addu	$3,$3,$2
	lw	$2,0($3)
	lw	$3,g_GfxWorkBufferSize
	sw	$17,g_GfxCurContext
	sw	$2,g_GfxCurWorkBuffer
	sw	$2,g_GfxCurWorkBufferBase
	addu	$2,$2,$3
	sw	$2,g_GfxCurWorkBufferEnd
	beq	$16,$0,$L91
$L92:
	lw	$4,0($16)
	jal	HeapFree
	lw	$16,4($16)
	#nop
	bne	$16,$0,$L92
$L91:
	la	$3,g_GfxSpriteTileListHeads
	sll	$2,$17,2
	addu	$2,$2,$3
	sw	$0,0($2)
	lw	$31,24($sp)
	lw	$17,20($sp)
	lw	$16,16($sp)
	addu	$sp,$sp,32
	j	$31
	.end	GfxSetRenderContext
	.text
	.ent	GfxQueueSpriteTileData
GfxQueueSpriteTileData:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	lw	$5,g_GfxCurWorkBuffer
	#nop
	addu	$2,$5,8
	sw	$2,g_GfxCurWorkBuffer
	beq	$5,$0,$L95
	lw	$2,g_GfxCurContext
	la	$3,g_GfxSpriteTileListHeads
	sw	$4,0($5)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$3,0($2)
	#nop
	sw	$3,4($5)
	sw	$5,0($2)
$L95:
	j	$31
	.end	GfxQueueSpriteTileData
	.text
	.ent	GfxQueueImageTransfer
GfxQueueImageTransfer:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	lw	$8,g_GfxCurWorkBuffer
	lw	$2,g_GfxCurWorkBufferEnd
	lw	$3,16($sp)
	addu	$9,$8,16
	sltu	$2,$9,$2
	beq	$2,$0,$L97
	lw	$2,g_GfxCurContext
	sh	$3,6($8)
	la	$3,g_GfxImageList
	sh	$5,0($8)
	sh	$6,2($8)
	sh	$7,4($8)
	sw	$4,8($8)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$3,0($2)
	sw	$9,g_GfxCurWorkBuffer
	sw	$3,12($8)
	sw	$8,0($2)
$L97:
	j	$31
	.end	GfxQueueImageTransfer
	.text
	.ent	SpriteSetTaskHandler
SpriteSetTaskHandler:
	.frame	$sp,24,$31		# vars= 0, regs= 1/0, args= 16, extra= 0
	.mask	0x80000000,-8
	.fmask	0x00000000,0
	subu	$sp,$sp,24
	lui	$2,%hi(g_SpriteTaskHandlers) # high
	addiu	$2,$2,%lo(g_SpriteTaskHandlers) # low
	sll	$5,$5,2
	addu	$5,$5,$2
	sw	$31,16($sp)
	lw	$5,0($5)
	jal	WorkListSetTaskCallback
	lw	$31,16($sp)
	addu	$sp,$sp,24
	j	$31
	.end	SpriteSetTaskHandler
	.text
	.ent	SpriteDrawProjected
SpriteDrawProjected:
	.frame	$sp,64,$31		# vars= 32, regs= 3/0, args= 16, extra= 0
	.mask	0x80030000,-8
	.fmask	0x00000000,0
	subu	$sp,$sp,64
	sw	$31,56($sp)
	sw	$17,52($sp)
	sw	$16,48($sp)
	lw	$17,4($4)
	#nop
	lw	$2,176($17)
	#nop
	srl	$2,$2,8
	andi	$2,$2,0x0001
	beq	$2,$0,$L100
	lbu	$2,D_800C3664
	#nop
	bne	$2,$0,$L99
$L100:
	lh	$2,2($17)
	lui	$16,%hi(g_GfxBaseMatrix) # high
	sh	$2,16($sp)
	lh	$2,6($17)
	addiu	$16,$16,%lo(g_GfxBaseMatrix) # low
	sh	$2,18($sp)
	lh	$2,10($17)
	move	$4,$16
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	sh	$2,20($sp)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetTransMatrix
	move	$4,$16
	.set	macro
	.set	reorder

	addu	$4,$sp,16
	addu	$5,$sp,40
	move	$6,$5
	.set	noreorder
	.set	nomacro
	jal	RotTransPers
	addu	$7,$sp,44
	.set	macro
	.set	reorder

	lw	$3,g_GfxOTDepthShift
	lh	$4,48($17)
	sra	$2,$2,$3
	lw	$3,44($sp)
	#nop
	andi	$3,$3,0x8000
	.set	noreorder
	.set	nomacro
	beq	$3,$0,$L101
	addu	$5,$2,$4
	.set	macro
	.set	reorder

	move	$5,$0
$L101:
	lw	$3,60($17)
	#nop
	srl	$2,$3,24
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L102
	sh	$5,46($17)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SpriteUpdateTransformMatrix
	move	$4,$17
	.set	macro
	.set	reorder

	lh	$2,2($17)
	#nop
	sw	$2,24($sp)
	lh	$2,6($17)
	#nop
	sw	$2,28($sp)
	lh	$2,10($17)
	#nop
	sw	$2,32($sp)
	lw	$4,32($17)
	addu	$5,$sp,24
	.set	noreorder
	.set	nomacro
	jal	TransMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$4,32($17)
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$4,32($17)
	.set	noreorder
	.set	nomacro
	jal	SetTransMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$2,60($17)
	#nop
	srl	$2,$2,25
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	bne	$2,$0,$L104
	li	$5,4095			# 0x00000fff
	.set	macro
	.set	reorder

	lh	$5,48($17)
$L104:
	addu	$2,$5,-1
	sltu	$2,$2,4095
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L99
	move	$4,$17
	.set	macro
	.set	reorder

	lw	$2,g_GfxCurOT
	sll	$5,$5,2
	.set	noreorder
	.set	nomacro
	jal	func_8001E3D8
	addu	$5,$2,$5
	.set	macro
	.set	reorder

	j	$L99
$L102:
	srl	$2,$3,29
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L109
	addu	$2,$5,-1
	.set	macro
	.set	reorder

	lw	$2,112($17)
	#nop
	lh	$5,46($2)
	#nop
	addu	$2,$5,-1
$L109:
	sltu	$2,$2,4095
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L99
	move	$4,$17
	.set	macro
	.set	reorder

	lw	$2,g_GfxCurOT
	sll	$5,$5,2
	.set	noreorder
	.set	nomacro
	jal	SpriteDrawFrame
	addu	$5,$2,$5
	.set	macro
	.set	reorder

$L99:
	lw	$31,56($sp)
	lw	$17,52($sp)
	lw	$16,48($sp)
	addu	$sp,$sp,64
	j	$31
	.end	SpriteDrawProjected
	.text
	.ent	SpriteDrawTile
SpriteDrawTile:
	.frame	$sp,48,$31		# vars= 16, regs= 4/0, args= 16, extra= 0
	.mask	0x80070000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,48
	sw	$31,44($sp)
	sw	$18,40($sp)
	sw	$17,36($sp)
	sw	$16,32($sp)
	lw	$17,4($4)
	#nop
	lhu	$2,52($17)
	#nop
	bne	$2,$0,$L111
	lw	$18,g_GfxCurWorkBuffer
	lw	$2,g_GfxCurWorkBufferEnd
	addu	$3,$18,12
	sltu	$2,$3,$2
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L111
	lui	$16,%hi(g_GfxBaseMatrix) # high
	.set	macro
	.set	reorder

	lh	$2,2($17)
	#nop
	sh	$2,16($sp)
	lh	$2,6($17)
	addiu	$16,$16,%lo(g_GfxBaseMatrix) # low
	sh	$2,18($sp)
	lh	$2,10($17)
	move	$4,$16
	sw	$3,g_GfxCurWorkBuffer
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	sh	$2,20($sp)
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetTransMatrix
	move	$4,$16
	.set	macro
	.set	reorder

	addu	$4,$sp,16
	addu	$5,$18,8
	addu	$6,$sp,24
	.set	noreorder
	.set	nomacro
	jal	RotTransPers
	move	$7,$6
	.set	macro
	.set	reorder

	lw	$3,g_GfxOTDepthShift
	#nop
	sra	$2,$2,$3
	li	$3,2			# 0x00000002
	sh	$2,46($17)
	sb	$3,3($18)
	lw	$3,40($17)
	move	$5,$18
	sw	$3,4($5)
	lw	$4,g_GfxCurOT
	sll	$16,$2,2
	.set	noreorder
	.set	nomacro
	jal	AddPrim
	addu	$4,$4,$16
	.set	macro
	.set	reorder

	lw	$5,g_GfxCurWorkBuffer
	lw	$2,g_GfxCurWorkBufferEnd
	addu	$3,$5,8
	sltu	$2,$3,$2
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L111
	li	$2,1			# 0x00000001
	.set	macro
	.set	reorder

	sw	$3,g_GfxCurWorkBuffer
	li	$3,-520093696			# 0xe1000000
	sb	$2,3($5)
	lw	$4,g_GfxCurOT
	lw	$2,60($17)
	addu	$4,$4,$16
	andi	$2,$2,0x0060
	or	$2,$2,$3
	.set	noreorder
	.set	nomacro
	jal	AddPrim
	sw	$2,4($5)
	.set	macro
	.set	reorder

$L111:
	lw	$31,44($sp)
	lw	$18,40($sp)
	lw	$17,36($sp)
	lw	$16,32($sp)
	addu	$sp,$sp,48
	j	$31
	.end	SpriteDrawTile
	.text
	.ent	SpriteTaskNoOp
SpriteTaskNoOp:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	j	$31
	.end	SpriteTaskNoOp
	.text
	.ent	SpriteDrawModelParts
SpriteDrawModelParts:
	.frame	$sp,72,$31		# vars= 48, regs= 2/0, args= 16, extra= 0
	.mask	0x80010000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,72
	sw	$31,68($sp)
	sw	$16,64($sp)
	lw	$16,4($4)
	.set	noreorder
	.set	nomacro
	jal	SpriteUpdateTransformMatrix
	move	$4,$16
	.set	macro
	.set	reorder

	lw	$2,32($16)
	#nop
	lw	$2,52($2)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L116
	addu	$5,$sp,48
	.set	macro
	.set	reorder

	lh	$2,2($16)
	#nop
	sw	$2,48($sp)
	lh	$2,6($16)
	#nop
	sw	$2,52($sp)
	lh	$2,10($16)
	#nop
	sw	$2,56($sp)
	lw	$4,32($16)
	.set	noreorder
	.set	nomacro
	jal	TransMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lbu	$2,63($16)
	#nop
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	bne	$2,$0,$L117
	lui	$4,%hi(g_GfxBaseMatrix) # high
	.set	macro
	.set	reorder

	addiu	$4,$4,%lo(g_GfxBaseMatrix) # low
	lw	$5,32($16)
	addu	$6,$sp,16
	.set	noreorder
	.set	nomacro
	jal	CompMatrix
	addu	$5,$5,12
	.set	macro
	.set	reorder

$L117:
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	addu	$4,$sp,16
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetTransMatrix
	addu	$4,$sp,16
	.set	macro
	.set	reorder

	lw	$6,g_GfxCurOT
	lw	$2,32($16)
	lw	$3,g_GfxCurContext
	lhu	$7,66($16)
	sll	$3,$3,2
	addu	$3,$3,$2
	lw	$4,52($2)
	lw	$5,44($3)
	.set	noreorder
	.set	nomacro
	jal	ModelRenderPacket
	andi	$7,$7,0x0004
	.set	macro
	.set	reorder

$L116:
	lw	$31,68($sp)
	lw	$16,64($sp)
	addu	$sp,$sp,72
	j	$31
	.end	SpriteDrawModelParts
	.text
	.ent	SpriteDrawLitModelParts
SpriteDrawLitModelParts:
	.frame	$sp,160,$31		# vars= 120, regs= 4/0, args= 24, extra= 0
	.mask	0x80070000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,160
	sw	$31,156($sp)
	sw	$18,152($sp)
	sw	$17,148($sp)
	sw	$16,144($sp)
	lw	$18,4($4)
	.set	noreorder
	.set	nomacro
	jal	SpriteUpdateTransformMatrix
	move	$4,$18
	.set	macro
	.set	reorder

	lw	$2,32($18)
	#nop
	lw	$2,52($2)
	#nop
	beq	$2,$0,$L119
	lw	$2,64($18)
	#nop
	srl	$2,$2,1
	andi	$2,$2,0x0001
	beq	$2,$0,$L120
	.set	noreorder
	.set	nomacro
	jal	PushMatrix
	lui	$17,%hi(g_GfxColorMatrix) # high
	.set	macro
	.set	reorder

	lw	$2,32($18)
	#nop
	lhu	$2,76($2)
	#nop
	sh	$2,%lo(g_GfxColorMatrix)($17)
	lw	$2,32($18)
	#nop
	lhu	$2,78($2)
	addiu	$17,$17,%lo(g_GfxColorMatrix) # low
	sh	$2,6($17)
	lw	$2,32($18)
	#nop
	lhu	$2,80($2)
	addu	$16,$sp,72
	sh	$2,12($17)
	lw	$4,32($18)
	move	$5,$16
	.set	noreorder
	.set	nomacro
	jal	RotMatrix
	addu	$4,$4,68
	.set	macro
	.set	reorder

	move	$4,$16
	lw	$5,32($18)
	move	$6,$16
	.set	noreorder
	.set	nomacro
	jal	MulMatrix0
	addu	$5,$5,12
	.set	macro
	.set	reorder

	lui	$4,%hi(g_GfxLightSourceMatrix) # high
	addiu	$4,$4,%lo(g_GfxLightSourceMatrix) # low
	move	$5,$16
	addu	$16,$sp,104
	.set	noreorder
	.set	nomacro
	jal	MulMatrix0
	move	$6,$16
	.set	macro
	.set	reorder

	li	$4,32			# 0x00000020
	move	$5,$4
	.set	noreorder
	.set	nomacro
	jal	SetBackColor
	move	$6,$4
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetColorMatrix
	move	$4,$17
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetLightMatrix
	move	$4,$16
	.set	macro
	.set	reorder

	jal	PopMatrix
$L120:
	lh	$2,2($18)
	#nop
	sw	$2,56($sp)
	lh	$2,6($18)
	#nop
	sw	$2,60($sp)
	lh	$2,10($18)
	#nop
	sw	$2,64($sp)
	lw	$4,32($18)
	addu	$5,$sp,56
	.set	noreorder
	.set	nomacro
	jal	TransMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lbu	$2,63($18)
	#nop
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	bne	$2,$0,$L121
	addu	$6,$sp,24
	.set	macro
	.set	reorder

	lui	$4,%hi(g_GfxBaseMatrix) # high
	addiu	$4,$4,%lo(g_GfxBaseMatrix) # low
	lw	$5,32($18)
	.set	noreorder
	.set	nomacro
	jal	CompMatrix
	addu	$5,$5,12
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	addu	$4,$sp,24
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L127
	addu	$4,$sp,24
	.set	macro
	.set	reorder

$L121:
	lw	$4,32($18)
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$4,32($18)
	#nop
	addu	$4,$4,12
$L127:
	jal	SetTransMatrix
	lw	$2,60($18)
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$2,$L128
	srl	$2,$2,25
	.set	macro
	.set	reorder

	addu	$4,$sp,136
	.set	noreorder
	.set	nomacro
	jal	ReadGeomOffset
	addu	$5,$sp,140
	.set	macro
	.set	reorder

	li	$4,160			# 0x000000a0
	.set	noreorder
	.set	nomacro
	jal	SetGeomOffset
	li	$5,112			# 0x00000070
	.set	macro
	.set	reorder

	lw	$2,60($18)
	#nop
	srl	$2,$2,25
$L128:
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L124
	li	$2,16			# 0x00000010
	.set	macro
	.set	reorder

	lw	$16,g_GfxOTDepthShift
	lw	$3,32($18)
	sw	$2,g_GfxOTDepthShift
	li	$2,4076			# 0x00000fec
	sw	$2,16($sp)
	lbu	$2,60($18)
	lw	$6,g_GfxCurOT
	srl	$2,$2,5
	sw	$2,20($sp)
	lw	$2,g_GfxCurContext
	lw	$4,52($3)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$5,44($2)
	.set	noreorder
	.set	nomacro
	jal	func_800B1F6C
	move	$7,$0
	.set	macro
	.set	reorder

	sw	$16,g_GfxOTDepthShift
	j	$L125
$L124:
	lh	$2,48($18)
	lw	$3,32($18)
	sw	$2,16($sp)
	lbu	$2,60($18)
	lw	$6,g_GfxCurOT
	srl	$2,$2,5
	sw	$2,20($sp)
	lw	$2,g_GfxCurContext
	lw	$4,52($3)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$5,44($2)
	.set	noreorder
	.set	nomacro
	jal	func_800B1F6C
	move	$7,$0
	.set	macro
	.set	reorder

$L125:
	lw	$2,60($18)
	#nop
	bgez	$2,$L119
	lw	$4,136($sp)
	lw	$5,140($sp)
	jal	SetGeomOffset
$L119:
	lw	$31,156($sp)
	lw	$18,152($sp)
	lw	$17,148($sp)
	lw	$16,144($sp)
	addu	$sp,$sp,160
	j	$31
	.end	SpriteDrawLitModelParts
	.text
	.ent	SpriteDrawModelPartsInBaseMatrix
SpriteDrawModelPartsInBaseMatrix:
	.frame	$sp,96,$31		# vars= 56, regs= 3/0, args= 24, extra= 0
	.mask	0x80030000,-8
	.fmask	0x00000000,0
	subu	$sp,$sp,96
	sw	$31,88($sp)
	sw	$17,84($sp)
	sw	$16,80($sp)
	lw	$17,4($4)
	.set	noreorder
	.set	nomacro
	jal	SpriteUpdateTransformMatrix
	move	$4,$17
	.set	macro
	.set	reorder

	lw	$2,32($17)
	#nop
	lw	$2,52($2)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L130
	lui	$16,%hi(g_GfxBaseMatrix) # high
	.set	macro
	.set	reorder

	addiu	$16,$16,%lo(g_GfxBaseMatrix) # low
	lh	$2,2($17)
	move	$4,$16
	sh	$2,72($sp)
	lh	$2,6($17)
	addu	$5,$sp,72
	sh	$2,74($sp)
	lh	$2,10($17)
	addu	$6,$sp,56
	.set	noreorder
	.set	nomacro
	jal	ApplyMatrix
	sh	$2,76($sp)
	.set	macro
	.set	reorder

	lw	$2,20($16)
	lw	$3,56($sp)
	lw	$4,32($17)
	addu	$2,$2,$3
	sw	$2,32($4)
	lw	$2,24($16)
	lw	$3,60($sp)
	lw	$4,32($17)
	addu	$2,$2,$3
	sw	$2,36($4)
	lw	$2,28($16)
	lw	$3,64($sp)
	lw	$4,32($17)
	addu	$2,$2,$3
	sw	$2,40($4)
	lw	$4,32($17)
	.set	noreorder
	.set	nomacro
	jal	SetRotMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$4,32($17)
	.set	noreorder
	.set	nomacro
	jal	SetTransMatrix
	addu	$4,$4,12
	.set	macro
	.set	reorder

	lw	$2,60($17)
	#nop
	srl	$2,$2,25
	andi	$2,$2,0x0001
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L131
	li	$2,16			# 0x00000010
	.set	macro
	.set	reorder

	lw	$16,g_GfxOTDepthShift
	lw	$3,32($17)
	sw	$2,g_GfxOTDepthShift
	li	$2,4076			# 0x00000fec
	sw	$2,16($sp)
	lbu	$2,60($17)
	lw	$6,g_GfxCurOT
	srl	$2,$2,5
	sw	$2,20($sp)
	lw	$2,g_GfxCurContext
	lw	$4,52($3)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$5,44($2)
	.set	noreorder
	.set	nomacro
	jal	func_800B1F6C
	move	$7,$0
	.set	macro
	.set	reorder

	sw	$16,g_GfxOTDepthShift
	j	$L130
$L131:
	lh	$2,48($17)
	lw	$3,32($17)
	sw	$2,16($sp)
	lbu	$2,60($17)
	lw	$6,g_GfxCurOT
	srl	$2,$2,5
	sw	$2,20($sp)
	lw	$2,g_GfxCurContext
	lw	$4,52($3)
	sll	$2,$2,2
	addu	$2,$2,$3
	lw	$5,44($2)
	.set	noreorder
	.set	nomacro
	jal	func_800B1F6C
	move	$7,$0
	.set	macro
	.set	reorder

$L130:
	lw	$31,88($sp)
	lw	$17,84($sp)
	lw	$16,80($sp)
	addu	$sp,$sp,96
	j	$31
	.end	SpriteDrawModelPartsInBaseMatrix
	.text
	.ent	ResourceHelperGetTexCoords
ResourceHelperGetTexCoords:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	sll	$5,$5,1
	addu	$5,$5,$4
	lhu	$2,4($5)
	#nop
	addu	$2,$2,$4
	lh	$3,0($2)
	addu	$4,$2,4
	sw	$3,0($6)
	lhu	$2,4($2)
	lh	$3,16($4)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$3,$0,$L134
	sll	$2,$2,16
	.set	macro
	.set	reorder

	.set	noreorder
	.set	nomacro
	j	$L135
	sra	$5,$2,18
	.set	macro
	.set	reorder

$L134:
	sra	$5,$2,20
$L135:
	lh	$2,16($4)
	#nop
	sw	$2,0($7)
	lh	$3,18($4)
	lw	$2,16($sp)
	#nop
	sw	$3,0($2)
	lh	$3,20($4)
	lw	$2,20($sp)
	#nop
	sw	$3,0($2)
	lhu	$2,22($4)
	lw	$3,24($sp)
	andi	$2,$2,0xffc0
	sll	$2,$2,16
	sra	$2,$2,16
	addu	$2,$2,$5
	sw	$2,0($3)
	lhu	$2,24($4)
	lh	$3,2($4)
	andi	$2,$2,0xff00
	sll	$2,$2,16
	sra	$2,$2,16
	addu	$2,$2,$3
	lw	$3,28($sp)
	.set	noreorder
	.set	nomacro
	j	$31
	sw	$2,0($3)
	.set	macro
	.set	reorder

	.end	ResourceHelperGetTexCoords
	.text
	.ent	func_800263E4
func_800263E4:
	.frame	$sp,112,$31		# vars= 56, regs= 10/0, args= 16, extra= 0
	.mask	0xc0ff0000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,112
	sll	$5,$5,1
	lhu	$8,128($sp)
	addu	$5,$5,$4
	sw	$31,108($sp)
	sw	$fp,104($sp)
	sw	$23,100($sp)
	sw	$22,96($sp)
	sw	$21,92($sp)
	sw	$20,88($sp)
	sw	$19,84($sp)
	sw	$18,80($sp)
	sw	$17,76($sp)
	sw	$16,72($sp)
	sw	$0,56($sp)
	lhu	$2,4($5)
	lhu	$3,136($sp)
	lhu	$9,132($sp)
	sh	$8,16($sp)
	lbu	$8,140($sp)
	sw	$7,124($sp)
	sh	$9,24($sp)
	lbu	$9,144($sp)
	addu	$2,$2,$4
	sw	$2,48($sp)
	sb	$8,32($sp)
	lh	$2,0($2)
	#nop
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L137
	sb	$9,40($sp)
	.set	macro
	.set	reorder

	andi	$3,$3,0xffff
	li	$8,4			# 0x00000004
	sw	$3,60($sp)
	sw	$8,64($sp)
	sw	$6,68($sp)
$L141:
	lw	$9,48($sp)
	lw	$8,64($sp)
	#nop
	addu	$17,$9,$8
	lh	$2,8($17)
	lw	$8,60($sp)
	#nop
	mult	$2,$8
	lw	$9,124($sp)
	#nop
	sll	$2,$9,2
	addu	$2,$2,$9
	lw	$8,68($sp)
	sll	$2,$2,3
	mflo	$4
	#nop
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$4,$L142
	addu	$16,$8,$2
	.set	macro
	.set	reorder

	addu	$4,$4,4095
$L142:
	lh	$2,10($17)
	lw	$8,60($sp)
	#nop
	mult	$2,$8
	sra	$4,$4,12
	sw	$4,52($sp)
	lhu	$20,52($sp)
	mflo	$3
	#nop
	#nop
	bgez	$3,$L143
	addu	$3,$3,4095
$L143:
	lh	$2,4($17)
	lw	$8,60($sp)
	#nop
	mult	$2,$8
	sra	$fp,$3,12
	mflo	$4
	#nop
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$4,$L144
	move	$23,$fp
	.set	macro
	.set	reorder

	addu	$4,$4,4095
$L144:
	lh	$2,6($17)
	lw	$8,60($sp)
	#nop
	mult	$2,$8
	sra	$22,$4,12
	mflo	$2
	#nop
	#nop
	.set	noreorder
	.set	nomacro
	bgez	$2,$L145
	move	$19,$22
	.set	macro
	.set	reorder

	addu	$2,$2,4095
$L145:
	move	$4,$16
	.set	noreorder
	.set	nomacro
	jal	SetPolyFT4
	sra	$21,$2,12
	.set	macro
	.set	reorder

	move	$4,$16
	.set	noreorder
	.set	nomacro
	jal	SetSemiTrans
	move	$5,$0
	.set	macro
	.set	reorder

	move	$4,$16
	.set	noreorder
	.set	nomacro
	jal	SetShadeTex
	li	$5,1			# 0x00000001
	.set	macro
	.set	reorder

	lh	$4,16($17)
	lh	$6,22($17)
	lh	$7,24($17)
	.set	noreorder
	.set	nomacro
	jal	GetTPage
	move	$5,$0
	.set	macro
	.set	reorder

	sh	$2,22($16)
	lh	$4,18($17)
	lh	$5,20($17)
	.set	noreorder
	.set	nomacro
	jal	GetClut
	move	$18,$21
	.set	macro
	.set	reorder

	sh	$2,14($16)
	lbu	$9,32($sp)
	#nop
	beq	$9,$0,$L146
	lw	$8,52($sp)
	subu	$19,$0,$22
	subu	$20,$0,$8
$L146:
	lbu	$9,40($sp)
	#nop
	beq	$9,$0,$L147
	subu	$23,$0,$fp
	subu	$18,$0,$21
$L147:
	lhu	$4,0($17)
	lhu	$5,2($17)
	lhu	$6,4($17)
	lbu	$2,26($17)
	lhu	$7,6($17)
	bne	$2,$0,$L148
	lhu	$8,16($sp)
	#nop
	addu	$2,$8,$20
	addu	$3,$19,$2
	sh	$2,8($16)
	sh	$3,16($16)
	sh	$2,24($16)
	.set	noreorder
	.set	nomacro
	j	$L149
	sh	$3,32($16)
	.set	macro
	.set	reorder

$L148:
	lhu	$9,16($sp)
	#nop
	addu	$2,$9,$20
	addu	$3,$19,$2
	sh	$3,8($16)
	sh	$2,16($16)
	sh	$3,24($16)
	sh	$2,32($16)
$L149:
	lbu	$2,27($17)
	#nop
	bne	$2,$0,$L150
	lhu	$8,24($sp)
	#nop
	addu	$2,$8,$23
	sh	$2,10($16)
	sh	$2,18($16)
	addu	$2,$18,$2
	sh	$2,26($16)
	.set	noreorder
	.set	nomacro
	j	$L151
	sh	$2,34($16)
	.set	macro
	.set	reorder

$L150:
	lhu	$9,24($sp)
	#nop
	addu	$3,$9,$23
	addu	$2,$18,$3
	sh	$2,10($16)
	sh	$2,18($16)
	sh	$3,26($16)
	sh	$3,34($16)
$L151:
	lh	$2,32($16)
	lh	$3,8($16)
	#nop
	slt	$2,$2,$3
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L152
	addu	$2,$4,-1
	.set	macro
	.set	reorder

	move	$4,$2
	sll	$2,$2,16
	bgez	$2,$L152
	move	$4,$0
	addu	$6,$6,-1
$L152:
	lh	$2,34($16)
	lh	$3,10($16)
	#nop
	slt	$2,$2,$3
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L154
	addu	$2,$5,-1
	.set	macro
	.set	reorder

	move	$5,$2
	sll	$2,$2,16
	.set	noreorder
	.set	nomacro
	bgez	$2,$L157
	addu	$2,$4,$6
	.set	macro
	.set	reorder

	move	$5,$0
	addu	$7,$7,-1
$L154:
	addu	$2,$4,$6
$L157:
	addu	$3,$5,$7
	lw	$8,64($sp)
	lw	$9,68($sp)
	addu	$8,$8,28
	addu	$9,$9,80
	sw	$8,64($sp)
	sw	$9,68($sp)
	sb	$4,12($16)
	sb	$5,13($16)
	sb	$2,20($16)
	sb	$5,21($16)
	sb	$4,28($16)
	sb	$3,29($16)
	sb	$2,36($16)
	sb	$3,37($16)
	lw	$8,48($sp)
	lw	$9,56($sp)
	lh	$2,0($8)
	addu	$9,$9,1
	.set	noreorder
	.set	nomacro
	bne	$9,$2,$L141
	sw	$9,56($sp)
	.set	macro
	.set	reorder

$L137:
	lw	$8,48($sp)
	#nop
	lh	$2,0($8)
	lw	$31,108($sp)
	lw	$fp,104($sp)
	lw	$23,100($sp)
	lw	$22,96($sp)
	lw	$21,92($sp)
	lw	$20,88($sp)
	lw	$19,84($sp)
	lw	$18,80($sp)
	lw	$17,76($sp)
	lw	$16,72($sp)
	addu	$sp,$sp,112
	j	$31
	.end	func_800263E4
	.text
	.ent	ResourceHelperBuildSprites
ResourceHelperBuildSprites:
	.frame	$sp,72,$31		# vars= 8, regs= 10/0, args= 24, extra= 0
	.mask	0xc0ff0000,-4
	.fmask	0x00000000,0
	subu	$sp,$sp,72
	sw	$18,40($sp)
	move	$18,$0
	sll	$5,$5,1
	addu	$5,$5,$4
	sw	$22,56($sp)
	sw	$31,68($sp)
	sw	$fp,64($sp)
	sw	$23,60($sp)
	sw	$21,52($sp)
	sw	$20,48($sp)
	sw	$19,44($sp)
	sw	$17,36($sp)
	sw	$16,32($sp)
	sw	$6,80($sp)
	lhu	$2,4($5)
	lhu	$8,88($sp)
	addu	$21,$2,$4
	sh	$8,24($sp)
	lh	$2,0($21)
	lhu	$fp,92($sp)
	.set	noreorder
	.set	nomacro
	beq	$2,$0,$L159
	move	$22,$7
	.set	macro
	.set	reorder

	sll	$2,$22,2
	addu	$2,$2,$22
	sll	$23,$2,2
	li	$20,4			# 0x00000004
	move	$19,$6
	addu	$17,$21,$20
$L165:
	addu	$16,$19,$23
	.set	noreorder
	.set	nomacro
	jal	SetSprt
	move	$4,$16
	.set	macro
	.set	reorder

	addu	$20,$20,28
	lh	$4,18($17)
	lh	$5,20($17)
	.set	noreorder
	.set	nomacro
	jal	GetClut
	addu	$19,$19,40
	.set	macro
	.set	reorder

	move	$4,$16
	move	$5,$0
	.set	noreorder
	.set	nomacro
	jal	SetSemiTrans
	sh	$2,14($16)
	.set	macro
	.set	reorder

	move	$4,$16
	.set	noreorder
	.set	nomacro
	jal	SetShadeTex
	li	$5,1			# 0x00000001
	.set	macro
	.set	reorder

	lhu	$2,8($17)
	lhu	$3,10($17)
	lhu	$4,0($17)
	lhu	$5,2($17)
	lhu	$6,4($17)
	lhu	$8,24($sp)
	lhu	$7,6($17)
	addu	$2,$8,$2
	addu	$3,$fp,$3
	sh	$2,8($16)
	sh	$3,10($16)
	sb	$4,12($16)
	sb	$5,13($16)
	sh	$6,16($16)
	sh	$7,18($16)
	lh	$2,0($21)
	addu	$18,$18,1
	.set	noreorder
	.set	nomacro
	bne	$18,$2,$L165
	addu	$17,$21,$20
	.set	macro
	.set	reorder

$L159:
	addu	$17,$21,4
	lh	$4,16($17)
	lh	$6,22($17)
	lh	$7,24($17)
	.set	noreorder
	.set	nomacro
	jal	GetTPage
	move	$5,$0
	.set	macro
	.set	reorder

	sll	$4,$18,1
	sll	$3,$18,3
	addu	$3,$3,$4
	sll	$3,$3,2
	sll	$4,$22,2
	addu	$4,$4,$22
	sll	$4,$4,2
	move	$5,$0
	move	$6,$5
	lw	$8,80($sp)
	andi	$7,$2,0xffff
	sw	$0,16($sp)
	addu	$3,$8,$3
	.set	noreorder
	.set	nomacro
	jal	SetDrawMode
	addu	$4,$3,$4
	.set	macro
	.set	reorder

	lh	$2,0($21)
	#nop
	addu	$2,$2,1
	lw	$31,68($sp)
	lw	$fp,64($sp)
	lw	$23,60($sp)
	lw	$22,56($sp)
	lw	$21,52($sp)
	lw	$20,48($sp)
	lw	$19,44($sp)
	lw	$18,40($sp)
	lw	$17,36($sp)
	lw	$16,32($sp)
	addu	$sp,$sp,72
	j	$31
	.end	ResourceHelperBuildSprites
	.text
	.ent	ResourceHelperNoOp
ResourceHelperNoOp:
	.frame	$sp,0,$31		# vars= 0, regs= 0/0, args= 0, extra= 0
	.mask	0x00000000,0
	.fmask	0x00000000,0
	j	$31
	.end	ResourceHelperNoOp
