; The sound player, opened by "Super Famicom Sound" on the title screen. It has its own
; screen and controls and plays everything through the game's sound code, so songs and
; effects sound just as they do in the game. Leaving it restarts the game at the title.

.p816
.smart -
.include "menu.inc"

CHIP    = $0800
PLAYER  = $0A54         ; for the sound code: never mind the picture, send the drums at once
MONO    = $0A55
IRQS    = $0A56         ; for $4200
BARS    = $0A20
P_VOL   = $0A4C
NUMBER  = $0A35
LAST    = 39

DP      = $0F00         ; the game's list of changed map rows, unused here
ptr     = $00
pad     = $04
pad_old = $06
pad_new = $08
sound   = $0A
level   = $0B           ; 5 bars
bar     = $10
left    = $12
held    = $14

.segment "MENU"

menu:
  sei
  clc
  xce
  rep #$30
  .a16
  .i16
  lda #DP
  tcd
  sep #$20
  .a8
  lda #$80                ; registers and low memory
  pha
  plb
  lda #$01
  sta a:IRQS
  sta a:PLAYER
  sta a:$4200
  stz a:$420C
  lda #$80
  sta a:$2100
  stz a:MONO
  ldx #0
: stz a:DP,x
  inx
  cpx #$20
  bne :-
  ldx #$210D              ; no scrolling
: stz a:0,x
  stz a:0,x
  inx
  cpx #$2115
  bne :-
  lda #$80
  sta a:$2115
  stz a:$2105
  lda #$04
  sta a:$2107             ; map at word $0400
  lda #$01
  sta a:$210B             ; tiles at word $1000
  sta a:$212C
  stz a:$212D
  stz a:$2106
  stz a:$2123
  stz a:$212E
  stz a:$2130
  stz a:$2131
  ldx #$0400
  stx a:$2116
  ldx #$0400
: stz a:$2118
  stz a:$2119
  dex
  bne :-
  ldx #$1000              ; the game's own letters
  stx a:$2116
  ldx #$1801
  stx a:$4300
  ldx #FONT_AT
  stx a:$4302
  lda #FONT_BANK
  sta a:$4304
  ldx #64 * 16
  stx a:$4305
  lda #1
  sta a:$420B
  ldx #0                  ; and blocks for the bars: empty and full
: lda f:blocks,x
  sta a:$2118
  inx
  lda f:blocks,x
  sta a:$2119
  inx
  cpx #32
  bne :-
  stz a:$2121
  ldx #0
: lda f:colours,x
  sta a:$2122
  inx
  cpx #32
  bne :-
  ldx #0                  ; the texts: address, colour, letters, 0
@text:
  lda f:texts,x
  sta ptr
  inx
  lda f:texts,x
  inx
  xba
  lda ptr
  cmp #$FF
  beq @texts
  tay
  sty a:$2116
  lda f:texts,x
  inx
  sta ptr
@letter:
  lda f:texts,x
  inx
  cmp #0
  beq @text
  sec
  sbc #32
  sta a:$2118
  lda ptr
  sta a:$2119
  bra @letter
@texts:
  lda #2
  sta sound
  jsr play
  jsr draw
  lda #$0F
  sta a:$2100

main:
  lda a:$4210
: lda a:$4210
  bpl :-
  jsr draw
  jsl GAME_BANK + EFFECTS
  jsl AUDIO + 3
  jsr meters
: lda a:$4212
  lsr
  bcs :-
  rep #$20
  .a16
  lda a:$4218
  sta pad
  eor pad_old
  and pad
  sta pad_new
  lda pad
  sta pad_old
  sep #$20
  .a8
  lda pad_new+1
  bit #$30                ; Start or Select
  beq :+
  jmp leave
: lda pad+1               ; left and right repeat when held
  and #$03
  beq @up
  lda held
  inc held
  cmp #0
  beq @step
  cmp #28
  bcc @buttons
  lda #20
  sta held
@step:
  lda pad+1
  lsr
  lda sound
  bcc @back
  inc
  cmp #LAST+1
  bcc @new
  lda #1
  bra @new
@back:
  dec
  bne @new
  lda #LAST
@new:
  sta sound
  jsr play
  jmp main
@up:
  stz held
@buttons:
  lda pad_new
  bpl :+                  ; A
  jsr play
  jmp main
: bit #$40                ; X
  beq :+
  lda a:MONO
  eor #1
  sta a:MONO
: lda pad_new+1
  bmi :+                  ; B
  jmp main
:
  jsr quiet
  jmp main

quiet:
  jsl GAME_BANK + STOP
  rts

play:
  jsr quiet
  lda sound
  jsl GAME_BANK + SONG
  rts

; Back to the title. The sound chip starts over too, so it has to be asked first.
leave:
  jsr quiet
  jsl AUDIO + 15
  lda #$80
  sta a:$2100
  lda #$5A                ; a note for the start of the game, where it clears nothing
  sta a:$4372
  jml START

draw:
  ldx #$0400 + 7 * 32 + 15
  stx a:$2116
  lda sound
  ldy #0
: cmp #10
  bcc :+
  sbc #10
  iny
  bra :-
: pha
  tya
  clc
  adc #16
  jsr @digit
  pla
  clc
  adc #16
  jsr @digit
  ; its name
  ldx #$0400 + 9 * 32 + 8
  stx a:$2116
  rep #$20
  .a16
  lda sound
  and #$00FF
  asl
  asl
  asl
  asl
  tax
  sep #$20
  .a8
  ldy #16
: lda f:names,x
  sec
  sbc #32
  sta a:$2118
  lda #$08
  sta a:$2119
  inx
  dey
  bne :-
  ldx #$0400 + 22 * 32 + 13
  stx a:$2116
  ldx #0
  lda a:MONO
  beq :+
  ldx #6
: ldy #6
: lda f:modes,x
  sec
  sbc #32
  sta a:$2118
  lda #$04
  sta a:$2119
  inx
  dey
  bne :-
  ldy #0
  ldx #$0400 + 12 * 32 + 12
  stx bar
@bar:
  ldx bar
  stx a:$2116
  lda a:DP+level,y
  sta left
  ldx #15
@cell:
  lda left
  beq @empty
  dec left
  lda #65
  bra @put
@empty:
  lda #64
@put:
  sta a:$2118
  lda #$04
  sta a:$2119
  dex
  bne @cell
  rep #$20
  .a16
  lda bar
  clc
  adc #64
  sta bar
  sep #$20
  .a8
  iny
  cpy #5
  bne @bar
  rts
@digit:
  sta a:$2118
  lda #$08
  sta a:$2119
  rts

meters:                     ; loudness of each part, falling slowly
  ldy #0
  lda a:P_VOL
  jsr @one
  lda a:P_VOL+1
  jsr @one
  lda a:BARS+2
  jsr @one
  lda a:CHIP+$0C
  and #15
  jsr @one
  lda a:BARS+4
@one:
  cmp a:DP+level,y
  bcs :+
  lda a:DP+level,y
  dec
: sta a:DP+level,y
  iny
  rts

blocks:
  .res 12, 0
  .byte $FE, 0, 0, 0
  .byte 0, 0
  .repeat 6
  .byte $FE, $FE
  .endrepeat
  .byte 0, 0
; black, grey, white: then the title's magenta, then its orange
colours:
  .word $0000, $0000, $56B5, $7FFF
  .word $0000, $0000, $5D5B, $7E7F
  .word $0000, $0000, $4E3F, $5EBF
  .word $0000, $0000, $0000, $0000

.macro text row, col, colour, string
  .word $0400 + row * 32 + col
  .byte colour * 4, string, 0
.endmacro
texts:
  text 2, 7, 0, "ASTRO NINJA MAN DX"
  text 4, 6, 1, "SUPER FAMICOM SOUND"
  text 7, 9, 0, "SOUND"
  text 12, 4, 0, "LEFT"
  text 14, 4, 0, "RIGHT"
  text 16, 4, 0, "BASS"
  text 18, 4, 0, "NOISE"
  text 20, 4, 0, "DRUMS"
  text 24, 2, 0, "LEFT/RIGHT CHOOSE  A PLAY"
  text 25, 2, 0, "B STOP   X STEREO/MONO"
  text 26, 2, 0, "START  BACK TO TITLE"
  .word $FFFF
modes: .byte "STEREOMONO  "
.include "names.inc"
