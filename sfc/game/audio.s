; Sound of Astro Ninja Man DX on the Super Famicom, in a ROM bank of its own.
;
; The game's sound driver runs twice. The game's own copy only gets the effects. A
; second copy, here, gets the songs, with its own memory, so effects never silence the
; music. build.py turned their writes to the Famicom's sound chip ($4000-$4017) into
; writes to CHIP (songs) and CHIP_E (effects). audio_frame (effects, with each step of the
; game) and song_frame (songs, with each picture, so they keep their tempo when the game
; slows down) turn those into
; settings of the Super Famicom's sound chip: voice 0 and 1 = pulses, 2 = triangle,
; 3 = noise, 4 and 5 = sampled drums in turn, so that one can fade out while the next
; begins; 6 and 7 = the effects' pulse and noise, all they ever use.
;
; The drums of one song take up to 36 KB, most of the sound memory. They are sent
; while the game waits for the next picture (audio_idle), to the low or the high end of
; the memory, whichever the playing song does not use.

.p816
.smart -

CHIP     = $0800        ; what the songs' driver wrote, by register
CHIP_E   = $0840        ; and the effects' driver
MAP_SEL  = $0818        ; mapper: which window
DMC_BANK = $0819        ; PRG bank the samples come from
DATA_BANK = $081A       ; the driver's data bank

; the sound code's own direct page
DP       = $0A00
ptr      = $00          ; 3 bytes
count    = $03
number   = $05          ; of the last command sent to the sound chip
pad      = $06
pad_old  = $08
pad_new  = $0A
sound    = $0C
need     = $0E          ; the song's drum pack, $FF = none
tmp      = $10
tmp2     = $12
keys     = $14          ; voices to start
voice    = $15          ; drum voice in use, 4 or 5
p_hi     = $40          ; 3 bytes: high period bits of the pulses
p_low    = $43          ; 3 bytes: note counts as bass
p_slide  = $46          ; 6 bytes: period while a sweep runs
p_vol    = $4C          ; 3 bytes
e_wave   = $4F
fade     = $50          ; frames left of the song's fade, 0 = none
f_vol    = $51          ; song volume meanwhile
rush     = $53          ; send everything now, with the picture standing still
boom     = $52          ; frames a boss explosion still sounds
player   = $54          ; the sound player is open: no picture to take care of
mono     = $55
irqs     = $56          ; for $4200
job_top  = $57          ; 2 bytes: chunks sent to the low end from the top down
lock     = $59          ; how many of these routines are at work
beats    = $5A          ; frames of the songs still to play
FADE_FRAMES = 84
OWN_STACK = $1BFF
t_hi     = $1E
n_wave   = $1F
bars     = $20
tmp3     = $25
temp_kick = $26
reg_base = $28
ch       = $2A
slot_pack = $2C         ; 2 bytes: drum pack complete in the low and high slot
slot_dir = $2E
job_pack = $30          ; pack on its way, $FF = none
job_slot = $31
job_pos  = $32          ; chunks sent
want     = $34          ; pack to have next, $FF = none
song     = $35
hold     = $36          ; the song still plays: its drums must stay
src      = $38          ; 3 bytes
dst      = $3C
goal     = $3E

target   = $09E0        ; where to call the songs' driver
ARMED    = $09C6        ; see game.s
cache    = $0B00        ; last value of every sound chip register

; TAX copies the hidden upper half of A as well; this clears it
.macro index
  xba
  lda #0
  xba
  tax
.endmacro

.include "audio.inc"

.segment "AUDIO"

  jmp audio_start           ; fixed entry points, called with JSL
  jmp audio_frame
  jmp audio_idle
  jmp audio_song
  jmp audio_stop
  jmp audio_end
  jmp audio_beat
  jmp audio_hush

; The game's stack shares a page with its list of picture changes, so there is little
; room: this code has its own. Whatever interrupts it goes on using that one.
; On it: 1,s = A of the caller, 3,s = the caller's stack.
.macro enter
  php
  rep #$30
  .a16
  .i16
  pha
  phx
  phy
  phb
  phd
  lda #DP
  tcd
  tsx
  lda a:8,x
  cpx #$0200
  bcs :+
  ldy #OWN_STACK
  tya
  tcs
  lda a:8,x
: phx
  pha
  sep #$20
  .a8
  ; The data bank stays the game's: registers and low memory are in all of them, and
  ; the interrupt takes the game's bank from there.
  inc lock
.endmacro
.macro leave
  jsr unlock
  rep #$30
  .a16
  .i16
  pla
  plx
  txs
  pld
  plb
  ply
  plx
  pla
  plp
  rtl
  .a8
  .i16
.endmacro

; Call the songs' driver. A goes in, its data comes from the game's banks.
.macro driver address
  jsr to_driver
  .addr address
.endmacro
to_driver:
  sta tmp
  rep #$20
  .a16
  lda 1,s                   ; the address follows the call
  inc
  phx
  tax
  lda f:SOUND_BANK,x
  plx
  sta f:target
  lda 1,s
  inc
  inc
  sta 1,s
  sep #$20
  .a8
  lda tmp
  jsl DRIVER_CALL
  rts

.macro answer carry          ; for the caller
  rep #$20
  lda 3,s
  tax
  sep #$20
  lda a:10,x
  .if carry
  ora #$01
  .else
  and #$FE
  .endif
  sta a:10,x
.endmacro

; The sound chip goes back to waiting for a program, as after power-on.
audio_end:
  enter
  ldx #$5C
  lda #$FF
  jsr send_now
  lda #$81
  sta $2141
  lda number
  inc
  sta $2140
: lda $2143
  bne :-
  leave

; With every picture, from the interrupt. If that came in the middle of one of these
; routines, the one at work plays the frame when it is done.
audio_beat:
  enter
  inc beats
  leave

; The game stands still: the effects fall silent in a few steps, without a click. The
; next effects_out gives them their volume back.
audio_hush:
  enter
  .repeat 4, k
  ldx #$60 + (k & 2) * 8 + (k & 1)
  lda a:cache,x
  lsr
  jsr send
  .endrepeat
  leave

unlock:
  lda lock
  cmp #1
  bne @done
@next:
  lda beats
  beq @done
  dec beats
  jsr song_frame
  bra @next
@done:
  dec lock
  rts

audio_start:
  enter
  lda #$80
  sta irqs
  lda #$0F
  sta a:DRIVER_ZP+$FF       ; its master volume
  driver $8000
  lda #$FF
  sta slot_pack
  sta slot_pack+1
  sta job_pack
  sta need
  lda #FIRST_PACK
  sta want
  lda #4
  sta voice
  rep #$20
  .a16
  lda f:boot_block
  sta ptr
  sep #$20
  .a8
  lda f:boot_block+2
  sta ptr+2
  jsr upload
  jsr chip_setup
  jsr fresh
  jsr fresh_e
  leave

; After the driver's work of this frame. Changes made outside it, such as the game
; silencing everything, are noticed too, as the marks are set for the next one here.
audio_frame:
  enter
  lda boom
  beq :+
  dec boom
: jsr effects_out
  jsr fresh_e
  lda player                ; it runs without interrupts
  beq :+
  inc beats
: leave

song_frame:
  lda fade
  beq @play
  dec fade
  bne :+
  driver $8006              ; faded out: stop it
  bra @play
: index
  lda f:fade_curve,x
  sta f_vol
  cpx #FADE_FRAMES * 3 / 4  ; quiet enough to do without its drums
  bne @play
  stz hold
  lda #$FF
  sta need
@play:
  driver $800C
  jsr songs_out
fresh:
  lda #$FF                  ; to see what the driver writes
  sta CHIP+$03
  sta CHIP+$07
  sta CHIP+$0B
  sta CHIP+$15
  rts
fresh_e:
  lda #$FF
  sta CHIP_E+$03
  sta CHIP_E+$07
  sta CHIP_E+$0B
  sta CHIP_E+$15
  rts

; A = song or effect the game starts. Returns with carry set if it is done here.
audio_song:
  enter
  lda 1,s
  cmp #19
  bcc @song
  ; nothing may replace a boss's explosion, as the last effect wins otherwise
  cmp #25
  beq @big
  cmp #31
  beq @big
  lda boom
  bne @taken
@effect:
  answer 0
  leave
@big:
  ldx #76
  cmp #25
  beq :+
  ldx #189
: txa
  sta boom
  bra @effect
@taken:
  answer 1
  leave
@song:
  stz fade
  stz beats
  driver $8003
  answer 1
  lda 1,s
  cmp #2
  bcs :+
  jmp @no
:
  cmp #17
  bcc :+
  jmp @no
:
  sta song
  lda #1
  sta hold
  lda song
  index
  lda f:song_drums,x
  sta need
  cmp slot_pack
  beq @here
  cmp slot_pack+1
  beq @here
  sta want                  ; not loaded in time
  stz hold
  lda player
  bne :+
  lda song                  ; a boss appears: the game must not wait
  cmp #12
  bcs :+
  lsr
  bcs @no
: ldx #mute_regs_end - mute_regs - 1
: phx
  lda f:mute_regs,x
  index
  lda #0
  jsr send_now
  plx
  dex
  bpl :-
  php
  sei
  lda #0
  sta a:$4200
  inc rush
: jsr chunk
  lda job_pack
  cmp #$FF
  bne :-
  stz rush
  lda a:$4210               ; forget the interrupt that is due, or it comes right here
  lda a:$4211
  lda irqs
  sta a:$4200
  plp
  bra @loaded
@loaded:
  lda #1
  sta hold
  lda song
  index
@here:                      ; the one that usually follows
  lda f:song_next,x
  bmi @no
  index
  lda f:song_drums,x
  sta want
@no:
  leave

mute_regs: .byte $00,$01,$10,$11,$20,$21,$30,$31,$40,$41,$50,$51,$60,$61,$70,$71
mute_regs_end:

; The game stops the song. Before a stage it is the title's: get the stage's drums.
audio_stop:
  enter
  lda fade
  bne @no                   ; it is fading already
  lda a:$00BC               ; Every boss warning is one script that begins by stopping
  cmp #$80 + 45             ; the song: fade that one out instead.
  beq :+
  cmp #45
  bne @stop
: lda a:$0384
  cmp #$8B
  bne @stop
  lda a:$0385
  cmp #$B6
  bne @stop
  lda #FADE_FRAMES
  sta fade
  lda #255
  sta f_vol
  bra @no
@stop:
  lda 1,s
  driver $8006
  stz hold
  lda #$FF
  sta need
  lda song
  cmp #2
  bcc @no
  cmp #12
  bcc @no                   ; within a stage the boss's are coming already
  lda a:$0321
  cmp #6
  bcs @no
  index
  lda f:stage_song,x
  index
  lda f:song_drums,x
  sta want
@no:
  leave

; The game waits for the next picture: A = $B5 when it began. Send drums meanwhile.
audio_idle:
  enter
  dec lock                  ; chunk keeps clear of the interrupt by itself
@wait:
  lda a:$00B5
  cmp 1,s
  bne @done
  jsr chunk
  bra @wait
@done:
  inc lock
  leave

; Send the next 32 bytes of drums, if there are any to send and the time is right.
chunk:
  lda want
  cmp #$FF
  beq @job
  cmp slot_pack
  beq @have
  cmp slot_pack+1
  beq @have
  cmp job_pack
  beq @have
  ; a new job, to the slot that the playing song does not use
  sta job_pack
  ldx #0
  lda need
  cmp slot_pack
  bne :+
  inx
: lda #$FF
  sta slot_pack,x
  txa
  sta job_slot
  stz job_pos
  stz job_pos+1
  stz job_top
  stz job_top+1
@have:
  lda #$FF
  sta want
@job:
  lda job_pack
  cmp #$FF
  bne :+
@not:
  rts
: lda rush
  bne @now
  lda a:ARMED               ; a screen split is about to come
  bne @not
  ; not just before the picture ends: that interrupt must come on time
  lda $213F
  lda $2137
  lda $213D
  xba
  lda $213D
  and #1
  xba
  rep #$20
  .a16
  cmp #222 - 15
  bcc :+
  cmp #235
  bcs :+
  sep #$20
  .a8
  rts
@now:
  rep #$20
  .a16
: ; the first three chunks are the sample directory
  lda job_pack
  and #$00FF
  asl
  asl
  asl
  sta tmp                   ; 8 bytes for each pack: address, bank, chunks, size
  tax
  lda job_pos
  cmp #3
  bcs @data
  asl
  asl
  asl
  asl
  asl
  sta tmp2
  lda job_slot
  and #$00FF
  beq :+
  lda #96
: clc
  adc tmp2
  tay
  adc f:packs,x
  sta src
  tya
  clc
  adc #DIR + DRUM_DIR * 4
  sta dst
  lda f:packs+2,x
  sta src+2
  jmp @send
@data:
  sbc #3
  asl
  asl
  asl
  asl
  asl
  sta tmp2                  ; offset
  lda job_slot
  and #$00FF
  bne @high
  lda hold                  ; once the other pack is no longer needed: the rest from the
  and #$00FF                ; top down, for the drums needed first are there
  beq @down
  lda job_top
  beq @up
@down:
  lda job_top
  asl
  asl
  asl
  asl
  asl
  sta tmp2
  ldx tmp
  lda f:packs+6,x
  sec
  sbc #32
  sbc tmp2
  sta tmp2
  clc
  adc #DRUMS_LOW
  sta dst
  inc job_top
  dec job_pos               ; counted below
  bra @room
@up:
  lda tmp2
  clc
  adc #DRUMS_LOW
  sta dst
  adc #31
  sta goal
  lda hold
  and #$00FF
  beq @room
  ; keep off the playing song's pack in the high slot
  lda need
  and #$00FF
  cmp #$00FF
  beq @room
  asl
  asl
  asl
  tay
  tyx
  lda #DRUMS_END
  clc                       ; one less: its last byte must be below
  sbc f:packs+6,x
  cmp goal
  bcs @room
  bra @wait
@high:
  ldx tmp                   ; from the end downwards
  lda f:packs+6,x
  sec
  sbc #32
  sbc tmp2
  sta tmp2
  lda #DRUMS_END
  sec
  sbc f:packs+6,x
  clc
  adc tmp2
  sta dst
  lda hold
  and #$00FF
  beq @room
  lda need
  and #$00FF
  cmp #$00FF
  beq @room
  asl
  asl
  asl
  tax
  lda #DRUMS_LOW
  clc
  adc f:packs+6,x
  cmp dst
  beq @room
  bcc @room
@wait:
  sep #$20
  .a8
  rts
  .a16
@room:
  ldx tmp                   ; source, in 32 KB banks
  lda tmp2
  clc
  adc #192
  adc f:packs,x
  sta src
  lda f:packs+2,x
  sta src+2
  lda src
  bmi @send
  ora #$8000
  sta src
  inc src+2
@send:
  ; if it writes over the pack of a song that has ended, that one is gone
  sep #$20
  .a8
  lda hold
  bne :+
  lda job_slot
  eor #1
  index
  lda slot_pack,x
  cmp need
  beq :+
  lda #$FF
  sta slot_pack,x
: php
  sei
  stz a:$4200               ; no interrupts: both would use the sound chip's ports
  lda #$82
  sta $2141
  rep #$20
  .a16
  lda dst
  sta $2142
  sep #$20
  .a8
  lda number
  inc
  sta number
  sta $2140
: cmp $2140
  bne :-
  ldy #0
@unit:
  rep #$20
  .a16
  lda [src],y
  sta $2141
  sep #$20
  .a8
  inc number
  lda number
  sta $2140
: cmp $2140
  bne :-
  iny
  iny
  cpy #32
  bne @unit
  lda rush
  bne :+
  lda $4211
  lda irqs
  sta a:$4200
: plp
  rep #$20
  .a16
  inc job_pos
  ldx tmp
  lda job_pos
  clc
  adc job_top
  cmp f:packs+4,x
  sep #$20
  .a8
  bcs :+
  rts
:
  lda job_slot              ; all there
  index
  lda job_pack
  sta slot_pack,x
  cmp need                  ; the song that plays had to wait for it
  bne :+
  lda hold
  bne :+
  inc hold
  lda song
  index
  lda f:song_next,x
  bmi :+
  index
  lda f:song_drums,x
  sta want
: lda #$FF
  sta job_pack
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

; ptr = sound data block; the sound chip's boot program takes it
upload:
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
  rts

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
  sta e_wave
  rts
setup:
  .byte $6C,$60, $5C,$00, $4D,$00, $3D,$00, $2D,$00, $2C,$00, $3C,$00, $5D,$03
  .byte $00,0, $01,0, $10,0, $11,0, $30,0, $31,0, $60,0, $61,0, $70,0, $71,0
  .byte $05,0, $15,0, $25,0, $35,0, $45,0, $55,0, $65,0, $75,0
  .byte $07,$7F, $17,$7F, $27,$00, $37,$7F, $47,$00, $57,$00, $67,$7F, $77,$7F
  .byte $04,3, $14,3, $24,TRI_WAVE, $34,TRI_WAVE+SIZES, $64,3, $74,TRI_WAVE+SIZES
  .byte $20,TRI_LEVEL, $21,TRI_LEVEL
  .byte $40,DRUM_LEVEL, $41,DRUM_LEVEL, $50,DRUM_LEVEL, $51,DRUM_LEVEL
  .byte $02,0, $03,16, $12,0, $13,16, $22,0, $23,16, $32,0, $33,16, $62,0, $63,16, $72,0, $73,16
  .byte $0C,$7F, $1C,$7F, $6C,$20, $4C,$CF
  .byte $FF

; ---- one frame ----

songs_out:
  ldy #0
  jsr pulse
  ldy #1
  jsr pulse
  jsr triangle
  jsr noise
  jsr drums
  lda #TRI_LEVEL
  jsr faded
  ldx #$20
  jsr send
  ldx #$21
  jsr send
  lda #DRUM_LEVEL
  jsr faded
  ldx #$40
  jsr send
  ldx #$41
  jsr send
  ldx #$50
  jsr send
  ldx #$51
  jsr send
  bra start_voices
effects_out:
  ldy #2
  jsr pulse
  jsr noise_e
start_voices:
  lda keys
  beq :+
  ldx #$4C
  jsr send_now
  stz keys
: rts

; Y = 0 or 1, or 2 for the effects
pulse:
  sty ch
  tyx
  lda f:voice_regs,x
  sta reg_base
  stz reg_base+1
  lda f:chip_regs,x
  index                  ; to the Famicom's registers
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
  sta a:DP+p_vol,y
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
  sta a:DP+p_vol,y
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
  lda a:DP+p_vol,y
  sta tmp
  stz tmp+1
  ldx tmp
  cpy #2
  beq @middle
  lda mono
  bne @middle
  lda a:DP+p_low,y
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
: cpy #2
  beq :+
  lda tmp
  jsr faded
  sta tmp
  lda tmp2
  jsr faded
  sta tmp2
: ldx reg_base
  lda tmp
  jsr send
  inc reg_base
  ldx reg_base
  lda tmp2
  jmp send

voice_regs: .byte 0, $10, $60
chip_regs:  .byte 0, 4, CHIP_E - CHIP + 4

; A = volume of the song -> the same during its fade
faded:
  pha
  lda fade
  bne :+
  pla
  rts
: lda f_vol
  sta $4202
  pla
  sta $4203
  nop
  nop
  nop
  nop
  lda $4217
  rts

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

.macro noise_voice chip, reg, wave
  lda chip+$0C
  and #15
  sta tmp3
  bne :+
  ldx #reg+0
  jsr send
  lda #0
  ldx #reg+1
  jmp send
: lda chip+$0E           ; bit 7 = the short, tonal noise
  and #15
  sta tmp
  stz tmp+1
  lda chip+$0E
  bpl :+
  lda tmp
  ora #16
  sta tmp
: ldx tmp
  lda f:noise_wave,x
  cmp wave
  beq @pitch
  sta wave
  ldx #reg+4
  jsr send
  lda keys
  ora #1 << (reg / 16)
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
  ldx #reg+2
  jsr send
  lda tmp2+1
  ldx #reg+3
  jsr send
  lda tmp
  ora tmp3
  sta tmp
  ldx tmp
  lda f:noise_level,x
  .if reg = $30
  jsr faded
  .endif
  ldx #reg+0
  jsr send
  lda cache+reg
  ldx #reg+1
  jmp send
.endmacro
noise:    noise_voice CHIP, $30, n_wave
noise_e:  noise_voice CHIP_E, $70, e_wave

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
: ; which sample? Only if the song's drums have arrived
  lda need
  ldx #0
  cmp slot_pack
  beq :+
  ldx #24
  cmp slot_pack+1
  beq :+
  cmp job_pack              ; on its way: those that are there will do
  bne @none
  ldy job_slot-1
  cpy #$0100
  bcs :+
  ldx #0
: cmp #$FF
  beq @none
  stx slot_dir
  rep #$20
  .a16
  and #$FF
  asl
  tax
  lda f:drum_keys,x
  sta ptr
  sep #$20
  .a8
  lda #^drum_keys
  sta ptr+2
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
  lda need
  cmp job_pack
  bne @there
  rep #$20
  .a16
  and #$FF
  asl
  tax
  lda f:drum_arrive,x
  sta ptr
  lda tmp2
  and #$FF
  asl
  tay
  ldx job_slot-1
  cpx #$0100
  lda [ptr],y               ; chunks until this one is complete, with the directory's three
  bcs :+
  sbc #2
  cmp job_top
  bra :++
: cmp job_pos
:
  sep #$20
  .a8
  beq @there
  bcc @there
  rts
@there:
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
  clc
  adc slot_dir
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

