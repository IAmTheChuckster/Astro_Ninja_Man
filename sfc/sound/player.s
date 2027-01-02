; Stereo sound player for the Super Famicom.
;
; The game's own sound driver (PRG bank 62) runs unchanged in the processor's 6502
; mode, from bank 1. The builder turned its writes to the NES sound chip ($4000-$4017)
; into writes to $0800-$0817. Once a frame, audio_frame turns those into settings of
; the Super Famicom's sound chip: voice 0 and 1 = pulses, 2 = triangle, 3 = noise,
; 4 and 5 = sampled drums in turn, so that one can fade out while the next begins.
; Banks 2-9 are what the driver reads: itself at $8000 and song data bank 0-7 at $A000.

.p816
.smart -

CHIP     = $0800        ; what the driver wrote, by register
MAP_SEL  = $0818        ; mapper: which window
DMC_BANK = $0819        ; PRG bank the samples come from
DATA_BANK = $081A       ; the driver's data bank

; the player's own direct page
DP       = $0A00
ptr      = $00          ; 3 bytes
count    = $03
number   = $05          ; of the last command sent to the sound chip
pad      = $06
pad_old  = $08
pad_new  = $0A
sound    = $0C
mono     = $0D
pack     = $0E          ; drums loaded, $FF = none
tmp      = $10
tmp2     = $12
keys     = $14          ; voices to start
voice    = $15          ; drum voice in use, 4 or 5
p_hi     = $16          ; 2 bytes: high period bits of the pulses
p_low    = $18          ; 2 bytes: note counts as bass
p_slide  = $1A          ; 4 bytes: period while a sweep runs
t_hi     = $1E
n_wave   = $1F
bars     = $20          ; 5 levels to show
temp_kick = $26
reg_base = $28
ch       = $2A

cache    = $0B00        ; last value of every sound chip register

; TAX copies the hidden upper half of A as well; this clears it
.macro index
  xba
  lda #0
  xba
  tax
.endmacro

.include "tables.inc"

.segment "CODE"
font: .incbin "font.bin"
FONT_SIZE = * - font

reset:
  sei
  clc
  xce
  rep #$30
  .a16
  .i16
  ldx #$01FF
  txs
  lda #DP
  tcd
  lda #0
  ldx #$1FFE
@clear:
  cpx #$01F0
  beq @keep              ; nothing on the stack yet, but keep clear of it
  stz a:$0000,x
@keep:
  dex
  dex
  bpl @clear
  sep #$20
  .a8
  lda #$80
  sta $2100
  ldx #$2101
@ppu:
  stz $0000,x
  inx
  cpx #$2115
  bne @ppu
  lda #$80
  sta $2115
  ldx #$2123
@ppu2:
  stz $0000,x
  inx
  cpx #$2134
  bne @ppu2
  ldx #$4200
@cpu:
  stz $0000,x
  inx
  cpx #$420D
  bne @cpu
  jsr screen_setup
  lda #$FF
  sta pack
  lda #4
  sta voice
  lda #MONO
  sta mono
  lda #START
  sta sound
  ; the program for the sound chip
  lda #0
  jsr upload
  jsr chip_setup
  jsr play
  lda #$0F
  sta $2100
  lda #$01
  sta $4200              ; read the pads

main:
  lda $4210
@vblank:
  lda $4210
  bpl @vblank
  jsr draw
  jsr audio_frame
@pads:
  lda $4212
  lsr
  bcs @pads
  rep #$20
  .a16
  lda $4218
  sta pad
  eor pad_old
  and pad
  sta pad_new
  lda pad
  sta pad_old
  sep #$20
  .a8
  lda pad_new+1
  bit #$01               ; right
  beq :+
  lda sound
  inc
  cmp #40
  bcc @new
  lda #0
@new:
  sta sound
  jsr play
  bra main
: bit #$02               ; left
  beq :+
  lda sound
  dec
  bpl @new
  lda #39
  bra @new
: bit #$80               ; B
  beq :+
  jsr silence
  bra main
: lda pad_new
  bit #$80               ; A
  beq :+
  jsr play
  bra main
: bit #$40               ; X
  beq main
  lda mono
  eor #1
  sta mono
  lda #TRI_LEVEL
  jmp main

; ---- the game's driver ----

silence:
  lda #$0F
  sta a:$00FF              ; the driver's master volume
  lda #0
  jsl call_init
  jmp audio_out

play:
  jsr silence
  lda sound
  jsl call_play
  ; its drums, if it has any that are not loaded yet
  lda sound
  index
  lda f:song_drums,x
  bmi @done
  cmp pack
  beq @done
  sta pack
  inc
  jmp upload
@done:
  rts

; ---- talking to the sound chip ----

; X = register, A = value; sent only when it changes
send:
  cmp a:cache,x
  beq sent
send_now:
  sta a:cache,x
  sta $2142
  txa
  sta $2141
  lda number
  inc
  sta number
  sta $2140
@wait:
  cmp $2140
  bne @wait
sent:
  rts

; A = sound data block; the sound chip's boot program takes it
upload:
  rep #$30
  .a16
  and #$00FF
  pha
  asl
  tax
  lda f:pack_addr,x
  sta ptr
  plx
  sep #$20
  .a8
  lda f:pack_bank,x
  sta ptr+2
  cpx #0
  beq @boot
  ; quiet first, then ask our program to hand over
  ldx #$5C
  lda #$FF
  jsr send_now
  lda #$81
  sta $2141
  lda number
  inc
  sta $2140
@bye:
  lda $2143
  bne @bye
@boot:
  ldx #$BBAA
@ready:
  cpx $2140
  bne @ready
  lda #$CC
  sta temp_kick
@block:
  jsr next
  sta count
  jsr next
  sta count+1
  jsr next
  sta $2142
  jsr next
  sta $2143
  ldx count
  beq @run
  lda #1
  sta $2141
  lda temp_kick
  sta $2140
: cmp $2140
  bne :-
  ldx #0
@byte:
  jsr next
  sta $2141
  txa
  sta $2140
: cmp $2140
  bne :-
  inx
  cpx count
  bne @byte
  txa
  inc
  bne :+
  inc
: sta temp_kick
  bra @block
@run:
  stz $2141
  lda temp_kick
  sta $2140
: cmp $2140
  bne :-
  sta number
: lda $2143
  cmp #$5A
  bne :-
  lda pack
  cmp #$FF
  beq :+
  jsr chip_setup
: rts

; next byte of a block that may run over the end of a bank
next:
  lda [ptr]
  pha
  rep #$20
  .a16
  inc ptr
  bne :+
  lda #$8000
  sta ptr
  sep #$20
  .a8
  inc ptr+2
: sep #$20
  .a8
  pla
  rts

chip_setup:
  rep #$20
  .a16
  ldx #$7E
  lda #$FEFE             ; nothing known about the registers
: sta a:cache,x
  dex
  dex
  bpl :-
  sep #$20
  .a8
  ldx #0
@next:
  lda f:setup,x
  cmp #$FF
  beq @done
  sta tmp
  stz tmp+1
  inx
  lda f:setup,x
  inx
  phx
  ldx tmp
  jsr send_now
  plx
  bra @next
@done:
  stz keys
  lda #$FF
  sta n_wave
  rts
setup:
  .byte $6C,$60, $5C,$00, $4D,$00, $3D,$00, $2D,$00, $2C,$00, $3C,$00, $5D,$03
  .byte $00,0, $01,0, $10,0, $11,0, $30,0, $31,0
  .byte $05,0, $15,0, $25,0, $35,0, $45,0, $55,0
  .byte $07,$7F, $17,$7F, $27,$00, $37,$7F, $47,$00, $57,$00
  .byte $04,3, $14,3, $24,TRI_WAVE, $34,TRI_WAVE+SIZES
  .byte $20,TRI_LEVEL, $21,TRI_LEVEL
  .byte $40,DRUM_LEVEL, $41,DRUM_LEVEL, $50,DRUM_LEVEL, $51,DRUM_LEVEL
  .byte $02,0, $03,16, $12,0, $13,16, $22,0, $23,16, $32,0, $33,16
  .byte $0C,$7F, $1C,$7F, $6C,$20, $4C,$0F
  .byte $FF

; ---- one frame ----

audio_frame:
  lda #$FF               ; to see what the driver writes
  sta CHIP+$03
  sta CHIP+$07
  sta CHIP+$0B
  sta CHIP+$15
  jsl call_frame
audio_out:
  ldy #0
  jsr pulse
  ldy #1
  jsr pulse
  jsr triangle
  jsr noise
  jsr drums
  lda keys
  beq :+
  ldx #$4C
  jsr send_now
  stz keys
: rts

; Y = 0 or 1
pulse:
  sty ch
  tya
  asl
  asl
  asl
  asl
  sta reg_base           ; of the voice
  stz reg_base+1
  tya
  asl
  asl
  index                  ; to the NES registers
  stz tmp2+1
  lda a:CHIP+3,x
  cmp #$FF
  beq @held
  and #7
  sta a:DP+p_hi,y
  rep #$20
  .a16
  lda a:DP+p_hi,y
  and #7
  xba
  sta tmp
  lda a:CHIP+2,x
  and #$FF
  ora tmp
  cmp #LOW_PERIOD+1      ; decided once per note, so vibrato cannot move it
  sep #$20
  .a8
  lda #0
  rol
  sta a:DP+p_low,y
  bra @fresh
@held:
  lda a:CHIP+1,x
  bmi @sweep
@fresh:
  lda a:CHIP+2,x
  sta tmp
  lda a:DP+p_hi,y
  sta tmp+1
  bra @period
@sweep:                  ; only ever 1/8 up in period every frame
  rep #$20
  .a16
  tya
  asl
  tay
  lda a:DP+p_slide,y
  lsr
  lsr
  lsr
  clc
  adc a:DP+p_slide,y
  sta tmp
  ldy ch
  sep #$20
  .a8
@period:
  rep #$20
  .a16
  tya
  asl
  tay
  lda tmp
  cmp #$0800
  bcc :+
  lda #$07FF
: sta a:DP+p_slide,y
  sta tmp2
  ldy ch
  sep #$20
  .a8
  ; loudness
  lda a:CHIP,x
  and #15
  sta a:DP+bars,y
  rep #$20
  .a16
  lda tmp2
  cmp #$07FF
  bcs @mute
  cmp #8
  bcs @sounds
@mute:
  sep #$20
  .a8
  lda #0
  sta a:DP+bars,y
  jmp @level
  .a16
@sounds:
  sep #$20
  .a8
  ; wave: shape (the top two bits of the first register) and size
  lda a:CHIP,x
  rol
  rol
  rol
  and #3
  index
  lda f:shapes,x
  ldx tmp2
  clc
  adc f:pulse_size,x
  pha
  lda reg_base
  ora #4
  index
  pla
  jsr send
  rep #$20
  .a16
  lda tmp2
  asl
  tax
  lda f:pulse_pitch,x
  sta tmp
  sep #$20
  .a8
  lda reg_base
  ora #2
  sta reg_base
  ldx reg_base
  lda tmp
  jsr send
  inc reg_base
  ldx reg_base
  lda tmp+1
  jsr send
  lda reg_base
  and #$F0
  sta reg_base
@level:
  ldy ch
  lda a:DP+bars,y
  sta tmp
  stz tmp+1
  ldx tmp
  lda mono
  ora a:DP+p_low,y
  bne @middle
  lda f:vol_far,x
  sta tmp2
  lda f:vol_near,x
  bra @set
@middle:
  lda f:vol_mid,x
  sta tmp2
@set:
  sta tmp
  cpy #0                 ; pulse 1 is near on the left, pulse 2 on the right
  beq :+
  ldx tmp
  lda tmp2
  sta tmp
  txa
  sta tmp2
: ldx reg_base
  lda tmp
  jsr send
  inc reg_base
  ldx reg_base
  lda tmp2
  jmp send

shapes: .byte 0, SIZES, 2*SIZES, SIZES   ; 75 % sounds the same as 25 %

triangle:
  lda CHIP+$0B
  cmp #$FF
  beq @no_note
  and #7
  sta t_hi
  lda CHIP+$08
  bmi @steady
  beq @off
  ; a short note: our program in the sound chip ends it after this many 1/240 s
  sta tmp
  jsr @pitch
  lda #$DF
  ldx #$27
  jsr send_now
  lda #$FE
  sta cache+$27          ; the chip will change it by itself
  lda tmp
  ldx #$80
  bra @to_chip
@no_note:
  lda CHIP+$08
  bmi @steady
  rts
@steady:
  and #$7F
  beq @off
  lda #15
  sta bars+2
  jsr @pitch
  lda #$DF               ; in, over 2 ms
  bra @gain
@off:
  stz bars+2
  lda #$9F               ; out, over 2 ms
@gain:
  ldx #$27
  cmp cache+$27
  beq @same
  pha
  lda #0                 ; forget a short note that is still running
  ldx #$80
  jsr @to_chip
  pla
  ldx #$27
  jmp send_now
@same:
  rts
@to_chip:
  sta $2142
  txa
  sta $2141
  lda number
  inc
  sta number
  sta $2140
: cmp $2140
  bne :-
  rts
@pitch:
  lda #15
  sta bars+2
  lda CHIP+$0A
  sta tmp2
  lda t_hi
  sta tmp2+1
  ldx tmp2
  lda f:tri_size,x
  clc
  adc #TRI_WAVE
  ldx #$24
  jsr send
  rep #$20
  .a16
  lda tmp2
  asl
  tax
  lda f:tri_pitch,x
  sta tmp2
  sep #$20
  .a8
  lda tmp2
  ldx #$22
  jsr send
  lda tmp2+1
  ldx #$23
  jmp send

noise:
  lda CHIP+$0C
  and #15
  sta bars+3
  bne :+
  ldx #$30
  jsr send
  lda #0
  ldx #$31
  jmp send
: lda CHIP+$0E           ; bit 7 = the short, tonal noise
  and #15
  sta tmp
  stz tmp+1
  lda CHIP+$0E
  bpl :+
  lda tmp
  ora #16
  sta tmp
: ldx tmp
  lda f:noise_wave,x
  cmp n_wave
  beq @pitch
  sta n_wave
  ldx #$34
  jsr send
  lda keys
  ora #$08
  sta keys
@pitch:
  rep #$20
  .a16
  lda tmp
  asl
  tax
  lda f:noise_pitch,x
  sta tmp2
  lda tmp
  asl
  asl
  asl
  asl
  sta tmp
  sep #$20
  .a8
  lda tmp2
  ldx #$32
  jsr send
  lda tmp2+1
  ldx #$33
  jsr send
  lda tmp
  ora bars+3
  sta tmp
  ldx tmp
  lda f:noise_level,x
  ldx #$30
  jsr send
  lda cache+$30
  ldx #$31
  jmp send

drums:
  lda bars+4
  beq :+
  dec bars+4
: lda CHIP+$15
  cmp #$FF
  bne :+
  rts
: lda voice              ; whatever still sounds fades out over 2 ms
  asl
  asl
  asl
  asl
  ora #7
  sta tmp
  stz tmp+1
  ldx tmp
  lda #$9F
  jsr send
  lda CHIP+$15
  and #$10
  bne :+
  rts
: ; which sample?
  lda pack
  cmp #$FF
  beq @none
  rep #$20
  .a16
  and #$FF
  asl
  tax
  lda f:drum_keys,x
  sta ptr
  sep #$20
  .a8
  stz ptr+2
  lda [ptr]
  sta count
  ldy #1
  ldx #0
@look:
  lda [ptr],y
  iny
  cmp CHIP+$12
  bne @miss
  lda [ptr],y
  cmp CHIP+$13
  beq @hit
@miss:
  iny
  inx
  txa
  cmp count
  bne @look
@none:
  rts
@hit:
  stx tmp2
  lda voice
  eor #1
  sta voice
  ; The voice may still be running, faded to nothing. Key it off first, or the old
  ; drum is heard for a moment when the volume goes up for the new one.
  jsr voice_bit
  ldx #$5C
  jsr send_now
  lda voice
  asl
  asl
  asl
  asl
  sta reg_base
  stz reg_base+1
  ora #4
  index
  lda tmp2
  clc
  adc #DRUM_DIR
  jsr send
  rep #$20
  .a16
  lda CHIP+$10
  and #15
  asl
  tax
  lda f:drum_pitch,x
  sta tmp2
  sep #$20
  .a8
  lda reg_base
  ora #2
  index
  lda tmp2
  jsr send
  lda reg_base
  ora #3
  index
  lda tmp2+1
  jsr send
  lda reg_base
  ora #7
  index
  lda #$7F
  jsr send
  lda #0
  ldx #$5C
  jsr send_now
  jsr voice_bit
  ora keys
  sta keys
  lda #15
  sta bars+4
  rts

voice_bit:
  lda voice
  cmp #4
  beq :+
  lda #$20
  rts
: lda #$10
  rts

; ---- screen ----

.macro print row, col, text
  ldx #$0400 + row * 32 + col
  ldy #.loword(text)
  jsr print_at
.endmacro

screen_setup:
  stz $2105              ; mode 0
  lda #$04
  sta $2107              ; map at word $0400
  lda #$01
  sta $210B              ; tiles at word $1000
  lda #$01
  sta $212C
  ldx #0
  stx $2116
  ldx #$2000
: stz $2118
  stz $2119
  dex
  bne :-
  ldx #$1000
  stx $2116
  ldx #0
: lda f:font,x
  sta $2118
  inx
  lda f:font,x
  sta $2119
  inx
  cpx #FONT_SIZE
  bne :-
  stz $2121
  ldx #0
: lda f:colours,x
  sta $2122
  inx
  cpx #4
  bne :-
  print 3, 7, t_title
  print 5, 6, t_what
  print 8, 12, t_song
  print 11, 3, t_1
  print 13, 3, t_2
  print 15, 3, t_3
  print 17, 3, t_4
  print 19, 3, t_5
  print 23, 4, t_h1
  print 25, 4, t_h2
  rts
colours: .word $2400, $7FFF
t_title: .byte "ASTRO NINJA MAN DX",0
t_what:  .byte "SUPER FAMICOM SOUND",0
t_song:  .byte "SOUND",0
t_1:     .byte "LEFT",0
t_2:     .byte "RIGHT",0
t_3:     .byte "BASS",0
t_4:     .byte "NOISE",0
t_5:     .byte "DRUMS",0
t_h1:    .byte "LEFT/RIGHT CHOOSE  A PLAY",0
t_h2:    .byte "B STOP   X STEREO/MONO",0
t_st:    .byte "STEREO",0
t_mo:    .byte "MONO  ",0

print_at:
  stx $2116
  sty ptr
  stz ptr+2
: lda [ptr]
  beq :+
  sec
  sbc #32
  sta $2118
  stz $2119
  rep #$20
  .a16
  inc ptr
  sep #$20
  .a8
  bra :-
: rts

draw:
  ldx #$0400 + 8 * 32 + 18
  stx $2116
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
  sta $2118
  stz $2119
  pla
  clc
  adc #16
  sta $2118
  stz $2119
  lda mono
  beq :+
  print 21, 13, t_mo
  bra @bars
: print 21, 13, t_st
@bars:
  ldx #$0400 + 11 * 32 + 10
  stx tmp
  ldy #0
@bar:
  ldx tmp
  stx $2116
  lda a:DP+bars,y
  sta tmp2
  ldx #15
@cell:
  lda tmp2
  beq @empty
  dec tmp2
  lda #95
@empty:
  sta $2118
  stz $2119
  dex
  bne @cell
  rep #$20
  .a16
  lda tmp
  clc
  adc #64
  sta tmp
  sep #$20
  .a8
  iny
  cpy #5
  bne @bar
  rts

.segment "HEADER"
  .byte "ASTRO NINJA MAN SOUND"   ; 21 characters
  .byte $20, $00, $0A, $00, $00, $00, $00
  .word $FFFF, $0000
  .word 0, 0, stop, stop, stop, stop, 0, stop
  .word 0, 0, stop, 0, stop, stop, reset, stop

.segment "CODE"
stop: rti

; ---- bank 1: the driver, in 6502 mode ----

.segment "DRIVER"
  .incbin "driver.bin"          ; $8000-$9FFF

; In place of a write to the mapper: A = PRG bank.
  php
  pha
  lda MAP_SEL
  cmp #$C7
  bne @samples
  pla
  pha
  and #7
  clc
  adc #2
  pha
  plb                           ; song data is read through the data bank
  sta DATA_BANK
  pla
  plp
  rts
@samples:
  pla
  sta DMC_BANK
  plp
  rts

.macro in_driver address
  .local past
  pha
  phb
  phd
  pea 0
  pld                           ; the driver's zero page
  lda a:DATA_BANK
  bne past
  lda #2
past:
  pha
  plb
  lda 4,s                       ; what was in A
  sec
  xce
  .a8
  .i8
  jsr address
  clc
  xce
  rep #$10
  .i16
  pld
  plb
  pla
  rtl
.endmacro

call_init:  in_driver $8000
call_play:  in_driver $8003
call_frame: in_driver $800C
