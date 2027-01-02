; The game's 64 sprites, 8 x 16 pixels each, as two sprites of 8 x 8. Once for every
; sprite, without a loop: this is the longest job of a busy frame.
; In: 16-bit registers, data bank $7F, direct page $0200 (the game's sprite list).

.p816
.include "sprites.inc"          ; addresses from game.s

.segment "SPRITES"
.a16
.i16

all:
.repeat 64, k
.scope
  lda z:k * 4                   ; line
  and #$00FF
  cmp a:S_ZONE
  bcs @other
  lda z:k * 4 + 1               ; tile and attributes
  cmp a:S_LAST
  beq @again
  sta a:S_LAST
  and #$00FF
  asl
  asl
  tay
  lda a:T_STAMP,y
  cmp a:S_STAMP
  beq :+
  jsr tile
: lda z:k * 4 + 2
  and #$00FF
  tax
  lda f:attributes - 1,x        ; to the high byte
  and #$FF00
  ora a:T_SLOT,y
  bpl :+                        ; upside down: the halves change places
  inc
: sta a:S_UPPER
  sta a:OAM + k * 8 + 2
  eor #$0001
  sta a:S_LOWER
  bra @place
@other:
  cmp #$00EF
  bcc @low
  lda #$F000                    ; not on screen
  sta a:OAM + k * 8
  sta a:OAM + k * 8 + 4
  bra @next
@low:                           ; near the score
  ldx #k * 4
  ldy #k * 8
  jsl LOW_SPRITE
  bra @next
@again:
  lda a:S_UPPER
  sta a:OAM + k * 8 + 2
  lda a:S_LOWER
@place:
  sta a:OAM + k * 8 + 6
  sep #$21                      ; with carry
  .a8
  lda z:k * 4 + 3
  sta a:OAM + k * 8
  sta a:OAM + k * 8 + 4
  lda z:k * 4
  sbc #CROP - 1
  sta a:OAM + k * 8 + 1
  clc
  adc #8
  sta a:OAM + k * 8 + 5
  rep #$20
  .a16
@next:
.endscope
.endrepeat
  rtl

; Tile Y / 4 for the first time in this frame, A = the last frame that had it. If that was
; the one before, with the same graphics banks, its slot still holds.
tile:
  cmp a:S_PREV
  bne @find
  ldx a:T_SLOT,y
  lda a:S_STAMP
  sta a:USED,x
  sta a:T_STAMP,y
  rts
@find:
  tya
  lsr
  lsr
  sta a:S_TILE
  tax
  lda f:quarters,x
  and #$00FF
  tax
  lda a:S_TILE
  and #$003E
  ora a:win,x
  asl
  tax
  lda a:CACHE,x
  bpl @fetch
  and #$01FF
  sta a:T_SLOT,y
  tax
  lda a:S_STAMP
  sta a:USED,x
  sta a:T_STAMP,y
  rts
@fetch:                         ; its graphics are not in video memory
  jsl FIND_TILE
  rts

quarters:                       ; for each tile number: which word of `win`
.repeat 256, t
  .byte (t & $C0) >> 5 | (t & 1) << 3
.endrepeat

.include "attributes.inc"
