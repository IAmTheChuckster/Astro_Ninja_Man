; Astro Ninja Man DX on the Super Famicom.
;
; The game's own code runs in the processor's 8-bit mode. Each 32 KB ROM bank $80+n
; holds what the Famicom's processor saw with PRG bank n at $A000:
;   $8000 PRG bank 62, $A000 bank n, $C000 this file, $E000 bank 63.
; (The Famicom had the drum samples at $C000; the processor never read them.)
; Changing the bank at $A000 is therefore a jump to the same place in another bank.
;
; build.py turns the game's accesses to the Famicom's hardware into calls of the
; routines below. They must keep A, X, Y and the flags, as the writes did.
;
; The picture: while a frame's interrupts run, its screen splits are written down as
; HDMA tables, one table row per split. The next vertical blank sends that frame's
; graphics, tile map, sprites and colours, then shows it with those tables. So the
; picture is one frame behind the game, but always complete.

.p816
.smart -
.include "tables.inc"

; ---- memory ($0800-$1FFF is free) ----
MAP_SEL = $0818             ; what was written to the mapper and the picture chip
LATCH   = $081C             ; $081D takes writes that need no action
MIRROR  = $081E
MASK    = $0821

ptr_v   = $0900             ; Famicom picture chip: address, temporary address
ptr_t   = $0902
toggle  = $0904
fine_x  = $0905
ctrl    = $0906
chr_reg = $0908             ; mapper registers 0-7
v_set   = $0910             ; the address was set since the last split
cur     = $0912             ; line of the split being handled, -1 in vertical blank
next_e  = $0914
ready   = $0916             ; this frame's first part has been written down
region  = $0917
pal_new = $0918
buf     = $091A             ; 0 or $400: which scroll table is being written
top     = $091C             ; line on screen of the split
t1      = $0920             ; temporaries, saved by the interrupts
t2      = $0922
t3      = $0924
t4      = $0926
t5      = $0928
s_ptr   = $0930             ; scroll table: last row, its line, the line where the map wraps
s_line  = $0932
s_h     = $0934
s_v     = $0936
s_wrap  = $0938
b_ptr   = $0940             ; three byte tables: last row, its line, its value
b_line  = $0946
b_val   = $094C
q_in    = $0952
q_out   = $0954
o_next  = $0956             ; sprite slot taken last
p_in    = $0958             ; queue of sprite pieces
p_out   = $095A
stamp   = $095C             ; number of this frame
hud_new = $095E             ; line where the sprites' banks change, and last frame's
hud     = $0960
hud_reg = $099A             ; 6 bytes
fresh   = $09C0
vector  = $09C2
hdma    = $09C5
armed   = $09C6             ; a split is still to come
fx_run  = $09E8
to_title = $09E9        ; coming back from the sound player
star_t  = $09EA             ; the extra stars: frames so far, and how long they still show
star_on = $09EC
STAR_END = 204 - CROP       ; the ground begins
busy    = $09C7             ; a split is being handled
working = $09EE             ; a frame is being worked on
waiting = $09EF             ; the game waits for the next picture,
begun   = $09F0             ; or has begun its work for this one after waiting,
owed    = $09F1             ; or went on with it past the next picture: begin the next at once
held    = $09F2             ; the next picture's graphics are not all there yet
b_set   = $09F4             ; find_set: the best set so far, its wrong banks, this one's
b_miss  = $09F6
b_n     = $09F8
b_pass  = $09FA
start_old = $09FC           ; Start was down
paused  = $09FD
start_got = $09FF           ; the game saw Start since `pause` last looked
top_reg = $09C8             ; 6 bytes
IRQ_STACK = $1EFF
BEAT_STACK = $1BFF          ; the sound code's, free whenever the game's own is in use
LOCK    = $0A59             ; see audio.s
BEATS   = $0A5A
pal     = $09A0             ; 32 bytes: Famicom colours
set_key = $0CC0             ; 8 x 4 graphics banks in each background set
set_use = $0CE0             ; 8 bytes
set_last = $0CE8            ; 8 bytes: key offset found last for each part of the picture
set_old = $0CF0             ; 8 bytes: set_use of the picture before
queue   = $0E00             ; graphics to send: bank word, target word
dirty   = $0F00             ; 64 tile map rows
SCROLL  = $1000             ; two tables of $400 bytes
BYTES   = $1800             ; two times three tables of $80 bytes
STACK   = $1FFF             ; used down to $1E00
RAW     = $7E4000           ; the two Famicom tile maps
CACHE   = $7F0000           ; for each pair of sprite tiles: its tile number + $8000, or 0
OWNER   = $7F8000           ; for each of 256 slots: which pair is in it
USED    = $7F8200           ; and the last frame that used it
PIECES  = $7F9000           ; queue: pair, slot
P_SIZE  = $400
OAM     = $7FA000           ; 512 bytes
T_STAMP = $7FA200           ; for each tile number: the last frame that worked it out,
T_SLOT  = $7FA202           ; and its slot
W_OLD   = $7FA600           ; 12 bytes: graphics banks when that was worked out
S_ZONE  = $7FA610
S_STAMP = $7FA612
S_LINE  = $7FA614
S_PREV  = $7FA616           ; the frame before, if it had the same graphics banks
win     = $7FA620           ; 16 words: graphics of each quarter of the tile numbers,
                            ; above and below the line where the sprites' banks change
S_LAST  = $7FA640           ; the last tile and attributes, or something else if they no longer hold
S_UPPER = $7FA644           ; the words for the two halves
S_LOWER = $7FA646
S_Y     = $7FA648
S_TILE  = $7FA64A
MAP     = $7E2000           ; the same as Super Famicom maps, then again for odd sets

Q_SIZE  = $100

.segment "SHIM"

; ---- fixed entry points ----
  jmp set_bank              ; C000: A = PRG bank for $A000
  jmp chr_a                 ; C003: mapper graphics registers
  jmp chr_x
  jmp chr_y
  jmp ctrl_a                ; C00C: $2000
  jmp scroll_a              ; C00F: $2005
  jmp addr_a                ; C012: $2006
  jmp addr_x
  jmp data_a                ; C018: $2007
  jmp data_x
  jmp data_y
  jmp irq_on                ; C021: $E001
  jmp irq_off               ; C024: $E000
  jmp flush                 ; C027: the game's video buffer
  jmp frame_set             ; C02A: in place of the call to the sound in the interrupt
  jmp driver_bank           ; C02D
  jmp song                  ; C030: in place of the jumps to the sound driver
  jmp stop
  jmp idle                  ; C036: the wait for the next picture
  jmp pad_1                 ; C039: read the controller; the game does it twice
  jmp pad_2
  jmp effects
  jmp first_colour
  jmp first_state
  jmp wave
  jmp hits

; The upper half of A must be clear where TAX follows with 16-bit X.
.macro enter16
  php
  rep #$30
  .a16
  .i16
  pha
  phx
  phy
.endmacro
.macro leave16
  rep #$30
  .a16
  .i16
  ply
  plx
  pla
  plp
  rts
  .a8
  .i8
.endmacro
.a8
.i8

; ---- mapper ----

driver_bank:                ; the sound driver also selects sample banks this way
  php
  pha
  lda a:MAP_SEL
  and #$07
  cmp #$07
  beq :+
  pla
  sta a:$0819
  plp
  rts
: pla
  plp
set_bank:
  php
  pha
  and #$3F
  ora #$80
  pha                       ; for the data bank
  pha                       ; for the program bank
  pea .loword(@there - 1)
  rtl
@there:
  plb
  pla
  plp
  rts

chr_x:
  php
  pha
  txa
  bra chr_1
chr_y:
  php
  pha
  tya
  bra chr_1
chr_a:
  php
  pha
chr_1:
  phx
  pha
  lda a:MAP_SEL
  and #$07
  tax
  pla
  sta a:chr_reg,x
  plx
  pla
  plp
  rts

; ---- picture chip registers ----

ctrl_a:
  php
  pha
  sta a:ctrl
  and #$03
  asl
  asl
  pha
  lda a:ptr_t+1
  and #$F3
  ora 1,s
  sta a:ptr_t+1
  pla
  pla
  plp
  rts

scroll_a:
  php
  pha
  pha
  lda a:toggle
  eor #1
  sta a:toggle
  beq @second
  pla
  pha
  and #7
  sta a:fine_x
  lda a:ptr_t
  and #$E0
  sta a:ptr_t
  pla
  lsr
  lsr
  lsr
  ora a:ptr_t
  sta a:ptr_t
  pla
  plp
  rts
@second:                    ; yyyyyYYY: coarse bits to 5-9, fine ones to 12-14
  rep #$20
  .a16
  lda 1,s
  and #$00F8
  asl
  asl
  pha
  lda 3,s
  and #$0007
  xba
  asl
  asl
  asl
  asl
  ora 1,s
  sta 1,s
  lda a:ptr_t
  and #$0C1F
  ora 1,s
  sta a:ptr_t
  pla
  sep #$20
  .a8
  pla
  pla
  plp
  rts

addr_x:
  php
  pha
  txa
  bra addr_1
addr_a:
  php
  pha
addr_1:
  pha
  lda a:toggle
  eor #1
  sta a:toggle
  beq @second
  pla
  and #$3F
  sta a:ptr_t+1
  pla
  plp
  rts
@second:
  pla
  sta a:ptr_t
  sta a:ptr_v
  lda a:ptr_t+1
  sta a:ptr_v+1
  lda #1
  sta a:v_set
  pla
  plp
  rts

data_x:
  php
  pha
  txa
  bra data_1
data_y:
  php
  pha
  tya
  bra data_1
data_a:
  php
  pha
data_1:
  rep #$30
  .a16
  .i16
  and #$00FF
  phx
  phy
  pha
  jsr put
  pla
  ply
  plx
  sep #$30
  .a8
  .i8
  pla
  plp
  rts

; A = byte for video memory at ptr_v. 16-bit A, X, Y. The byte is also at 3,s.
  .a16
  .i16
put:
  lda a:ptr_v
  and #$3FFF
  cmp #$2000
  bcs :+
  jmp @step
: cmp #$3F00
  bcs @colour
  ; which of the two maps
  tay
  lda a:MIRROR
  lsr
  tya
  bcc @side
  lsr                       ; one above the other: bit 11 chooses
@side:
  and #$0400
  sta a:t1
  tya
  and #$03FF
  cmp #$03C0
  bcs @attribute
  ora a:t1
  tax
  lsr
  lsr
  lsr
  lsr
  lsr
  tay
  sep #$20
  .a8
  lda #1
  sta a:dirty,y
  lda 3,s
  sta f:RAW,x
  rep #$20
  .a16
  txa
  asl
  tax
  sep #$20
  .a8
  lda 3,s
  sta f:MAP,x
  sta f:MAP+$1000,x
  rep #$20
  .a16
  jmp @step

@colour:
  and #$001F
  tax
  bit #$0003
  bne :+
  and #$000F
  tax
: sep #$20
  .a8
  lda 3,s
  and #$3F
  sta a:pal,x
  lda #1
  sta a:pal_new
  rep #$20
  .a16
  jmp @step

@attribute:                 ; colours of 4 x 4 tiles, two bits for each quarter
  ora a:t1
  tax
  sep #$20
  .a8
  lda 3,s
  cmp f:RAW,x
  bne :+
  jmp @same
:   sta f:RAW,x
  rep #$20
  .a16
  ; map word of the first tile: (y * 4 * 32 + x * 4) * 2
  txa
  and #$0007
  asl
  asl
  asl
  sta a:t2
  txa
  and #$0038
  asl
  asl
  asl
  asl
  asl
  ora a:t2
  asl a:t1
  ora a:t1
  tax
  ; its four rows
  lsr
  lsr
  lsr
  lsr
  lsr
  lsr
  tay
  sep #$20
  .a8
  lda #1
  sta a:dirty,y
  sta a:dirty+1,y
  sta a:dirty+2,y
  sta a:dirty+3,y
  .repeat 4, q
  lda 3,s
  .if q = 0
  asl
  asl
  .elseif q = 2
  lsr
  lsr
  .elseif q = 3
  lsr
  lsr
  lsr
  lsr
  .endif
  and #$0C
  .repeat 4, k
  sta f:MAP + 1 + (q & 1) * 4 + (q / 2) * 128 + (k & 1) * 2 + (k / 2) * 64,x
  .endrepeat
  ora #$01
  .repeat 4, k
  sta f:MAP + $1001 + (q & 1) * 4 + (q / 2) * 128 + (k & 1) * 2 + (k / 2) * 64,x
  .endrepeat
  .endrepeat
@same:
  rep #$20
  .a16
@step:
  lda a:ctrl
  and #$0004
  beq :+
  lda #31
: sec
  adc a:ptr_v
  and #$7FFF
  sta a:ptr_v
  rts
  .a8
  .i8

; The game queues its video writes from $0100 up and pulled them with the stack
; pointer. $7E = where the queue starts; each entry: count, address, bytes.
flush:
  ldx $7E
@entry:
  lda a:$0100,x
  beq @end
  cmp #$FE
  beq @row
  cmp #$FD
  beq @column
  cmp #$FF
  bne @write
  ldx #$14
  bra @entry
@row:
  lda $B0
  jsr ctrl_a
  inx
  bra @entry
@column:
  lda $B0
  ora #$04
  jsr ctrl_a
  inx
  bra @entry
@write:
  tay
  inx
  lda a:$0100,x
  bmi @fill
  jsr addr_a
  inx
  lda a:$0100,x
  jsr addr_a
  rep #$30
  .a16
  .i16
@byte:
  inx
  phx
  phy
  lda a:$0100,x
  and #$00FF
  pha
  jsr put
  pla
  ply
  plx
  dey
  bne @byte
  sep #$30
  .a8
  .i8
  inx
  jmp @entry
@fill:
  and #$3F
  jsr addr_a
  inx
  lda a:$0100,x
  jsr addr_a
  inx
  rep #$30
  .a16
  .i16
  phx
  lda a:$0100,x
  and #$00FF
  pha
@again:
  phy
  lda 3,s                   ; where `put` looks for it
  pha
  jsr put
  pla
  ply
  dey
  bne @again
  pla
  plx
  sep #$30
  .a8
  .i8
  inx
  jmp @entry
@end:
  stx $7E
  lda #0
  sta $79
  rts

; ---- split interrupts ----

irq_off:
  php
  pha
  lda #$80
  sta a:$4200
  lda a:$4211
  stz a:armed
  pla
  plp
  rts

; On the Famicom the interrupt comes LATCH + 1 lines after the last one. Here the
; splits are only written down, so it comes at once and next_e tells the line. They
; all run before the game works on the next frame, which changes their settings.
irq_on:
  enter16
  lda a:LATCH
  and #$00FF
  sec
  adc a:cur
  sta a:next_e
  tax
  sep #$20
  .a8
  stz a:armed
  cpx #240
  bcs @none
  inc a:armed
  lda a:busy                ; in a split: the next one follows right after it
  bne @none
  lda a:$213F
  lda a:$2137
  lda a:$213D
  xba
  lda a:$213D
  and #1
  xba
  rep #$20
  .a16
  inc
  inc
  cmp #262
  bcc :+
  lda #0
: sta a:$4209
  sep #$20
  .a8
  lda #$A0
  sta a:$4200
@none:
  leave16

; ---- interrupts ----
; The vectors are in bank 0 and jump to these in bank $80.

irq:
  rep #$30
  .a16
  .i16
  pha
  phx
  phy
  phb
  phd
  lda #0
  tcd
  tsx
  cpx #$0200
  bcs :+                    ; already on one of my stacks
  lda #IRQ_STACK
  tcs
: phx
  phk
  plb
  .repeat 5, k
  lda t1 + k * 2
  pha
  .endrepeat
  sep #$20
  .a8
  lda $4211
  lda #1
  sta busy
@again:
  rep #$30
  .a16
  lda next_e
  sta cur
  sep #$30
  .a8
  .i8
  stz armed
  stz v_set
  phk                       ; the game's RTI comes back here
  pea .loword(@back)
  php
  jmp $F720
@back:
  phk
  plb
  rep #$30
  .a16
  .i16
  lda cur
  cmp #240
  bcs :+
  jsr split
: sep #$20
  .a8
  lda armed
  bne @again
  stz busy
  rep #$30
  .a16
  .repeat 5, k
  pla
  sta t5 - k * 2
  .endrepeat
  plx
  txs
  pld
  plb
  ply
  plx
  pla
  rti
  .a8
  .i8

; Start during a game stops it, and again lets it go on. Carry set = it stands still.
; Only called while the game waits for the next picture.
.a8
.i8
pause:
  lda $B8                   ; in a game, and not the demo
  cmp #2
  bne @no
  lda $B9
  cmp #1
  bne @no
  lda $77
  bne @no
  lda #1
  sta $4016
  stz $4016
  lda $4016                 ; B, Y, Select, Start
  lda $4016
  lda $4016
  lda $4016
  and #1
  ora start_got             ; even if it was short
  stz start_got
  tax
  eor start_old
  stx start_old
  beq @sound
  txa
  beq @sound                ; let go
  lda paused
  eor #1
  sta paused
@sound:
  lda paused
  beq :+
  jsl AUDIO + 21            ; the music goes on, the effects do not
: lda paused
  lsr
  rts
@no:
  lda #1                    ; the press that began the game does not count
  sta start_old
  stz paused
  stz start_got
  clc
  rts

; The songs play on with every picture, even if the game is late. Not on the game's stack:
; that shares its page with the list of picture changes.
.macro beat
  rep #$30
  .a16
  .i16
  tsc
  tax
  cmp #$0200
  bcs :+
  lda #BEAT_STACK
  tcs
: phx
  jsl AUDIO + 18
  plx
  txs
.endmacro

nmi:
  sei                       ; the processor did this already, MAME does not
  rep #$30
  .a16
  .i16
  pha
  phx
  phy
  phb
  phd
  lda #0
  tcd
  sep #$20
  .a8
  phk
  plb
  lda $4210
  lda working               ; the last frame is not finished: show the old picture again.
  beq @free                 ; starting another on top of it would fill up the stack
  lda busy
  ora armed
  bne @count                ; a split must come on time
  beat
  jmp nmi_late
@count:
  inc a:BEATS
  jmp nmi_late
@free:
  lda busy
  bne @count
  lda armed
  beq :+
  inc a:BEATS
  rep #$20
  .a16
  lda #228                  ; the line counter runs on: try again just below
  sta $4209
  sep #$20
  .a8
  lda #$A0
  sta $4200
  jmp nmi_late
: lda hdma                  ; Before all the sending: if that takes until the picture begins,
  sta $420C                 ; it is too late for this, and the picture would be black.
  lda #$80
  sta $2100
  sta $4200
  rep #$20
  .a16
  .repeat 5, k
  lda t1 + k * 2
  pha
  .endrepeat
  tsc
  tax
  lda #STACK
  tcs
  phx
  sep #$20
  .a8
  stz held
  lda ready
  beq :+
  jsr show
: lda #$0F
  ldx paused-1              ; dimmed
  cpx #$0100
  bcc :+
  lda #$07
: sta $2100
  lda hdma
  sta $420C
  rep #$20
  .a16
  lda #$FFFF
  sta cur
  plx
  txs
  beat
  sep #$30
  .a8
  .i8
  lda held                  ; the old picture stays, and the game waits
  beq :+
  jmp nmi_done
: lda a:LOCK                ; The sound code is at work: a new step would use the sound chip
  bne @later                ; in the middle of that, and both would wait for it forever.
  lda waiting
  beq :+
  jsr pause
  bcc game_part
  jmp nmi_done
: lda begun                 ; The game is still at work, and this picture is on its way.
  beq game_part             ; Let it finish; `idle` then goes on with the next at once.
@later:
  lda #1
  sta owed
  jmp nmi_done
game_part:
  stz begun
  stz owed
  stz toggle
  lda ctrl
  bpl @rest
  lda #1
  sta working
  lda 13,s                  ; the game's bank
  sta vector+2
  ldx #$38
  stx vector
  ldx #$FF
  stx vector+1
  pha
  plb
  phb                       ; its RTI comes back below, in that bank
  pea .loword(@back)
  php
  jml [vector]
@back:
  phb                       ; it may have changed the bank
  pla
  sta 13,s
  lda a:fresh
  beq @rest
  stz a:fresh
  cli                       ; the splits go on meanwhile
  rep #$30
  .a16
  .i16
  jsr sprites
  sei
  sep #$20
  .a8
  lda #1
  sta a:ready
@rest:
  stz a:working
nmi_done:
  rep #$30
  .a16
  .i16
  .repeat 5, k
  pla
  sta a:t5 - k * 2
  .endrepeat
nmi_late:
  rep #$30
  pld
  plb
  ply
  plx
  pla
  rti
  .a8
  .i8

; The game set up the picture of a new frame and is about to play its sounds. It had
; just allowed interrupts; build.py moved that here.
frame_set:
  enter16
  jsr new_frame
  rep #$30
  .a16
  .i16
  lda #1
  sta a:fresh
  ply
  plx
  pla
  plp
  .a8
  .i8
  cli
  jsr $F98D
  jsl AUDIO + 3
  rts

song:                       ; A = number
  jsl AUDIO + 9
  bcs @done
  cmp #25                   ; a boss explodes: that comes before every other effect
  beq :+
  cmp #31
  bne :++
: pha
  jsr $8009
  pla
: jmp $8003
@done:
  rts
stop:
  jsl AUDIO + 12
  rts
effects:                    ; the driver's work for this frame, unless it has none
  lda $DF
  ora $E1
  beq :+
  lda #3                    ; a few more frames, to fall silent
  sta a:fx_run
: lda a:fx_run
  beq :+
  dec a:fx_run
  jmp $800C
: rts

idle:                       ; A = $B5
  pha
  lda #1
  sta a:working             ; an interrupt right here must not begin a frame as well
  lda a:owed
  beq @wait
  stz a:owed
  lda a:start_got           ; Start was pressed: go through the interrupt, to stop there
  beq :+
  lda a:start_old
  beq @wait
: lda a:ready               ; the last picture must be on screen: this one takes its tables
  bne @wait
  phk                       ; as if the interrupt came now
  pea .loword(@wait)
  php
  sei
  rep #$30
  .a16
  .i16
  pha
  phx
  phy
  phb
  phd
  phk
  plb
  .repeat 5, k
  lda t1 + k * 2
  pha
  .endrepeat
  lda #$FFFF
  sta cur
  sep #$30
  .a8
  .i8
  jmp game_part
@wait:
  stz a:working
  lda #1
  sta a:waiting
  pla
  jsl AUDIO + 6
  stz a:waiting
  pha
  lda #1
  sta a:begun
  pla
  rts

; The Famicom's A and B are B and Y here. A and X come after those eight bits; both
; count as the Famicom's A, so that every button fires.
.macro read_pad bits, other
: lda a:$4016
  lsr
  rol bits
  lsr
  rol other
  bcc :-
  lda a:$4016
  ora a:$4016
  lsr
  bcc :+
  lda #$80
  tsb bits
: rts
.endmacro
pad_1:
  jsr @read
  lda $80
  and #$10
  beq :+
  lda #1
  sta a:start_got
: rts
@read: read_pad $80, $81
pad_2: read_pad $86, $88

; After the sound player the game starts with its title, without the logo on white.
first_colour:
  ldx #$20
  lda a:to_title
  beq :+
  lda #$0F
  rts
: lda #$30
  rts
first_state:
  lda a:to_title
  beq :+
  stz a:to_title
  lda #1
  jmp $FD30
: lda #8
  jmp $FD30

; ---- writing down a frame ----
  .a16
  .i16

new_frame:
  inc a:stamp
  bne :+
  inc a:stamp               ; 0 = never
:
  jsr stars
  ldx a:hud_new             ; no such line: all sprites are above it
  bne :+
  ldx #$0100
: stx a:hud
  stz a:hud_new
  .repeat 3, k
  lda a:chr_reg + k * 2
  sta a:top_reg + k * 2
  .endrepeat
  lda a:buf
  eor #$0400
  sta a:buf
  clc
  adc #SCROLL
  sta a:s_ptr
  lda a:buf
  beq :+
  lda #$0180
: clc
  adc #BYTES
  sta a:b_ptr
  adc #$0080
  sta a:b_ptr+2
  adc #$0080
  sta a:b_ptr+4
  stz a:cur
  stz a:s_line
  stz a:b_line
  stz a:b_line+2
  stz a:b_line+4
  lda #$FFFF
  sta a:b_val
  sta a:b_val+2
  sta a:b_val+4
  lda a:set_use+0
  sta a:set_old+0
  stz a:set_use+0
  lda a:set_use+2
  sta a:set_old+2
  stz a:set_use+2
  lda a:set_use+4
  sta a:set_old+4
  stz a:set_use+4
  lda a:set_use+6
  sta a:set_old+6
  stz a:set_use+6
  sep #$20
  .a8
  stz a:region
  lda #1
  sta a:v_set
  rep #$20
  .a16
  lda a:ptr_t
  sta a:ptr_v
  jsr split
  lda #$FFFF
  sta a:cur
  rts

; More stars, in the three layers the game leaves free, each falling at its own speed.
; They show while the game shows its own, which are sprites.
stars:
  inc a:star_t
  sep #$20
  .a8
  lda a:$00B8
  cmp #2                    ; playing
  beq :+
  cmp #4                    ; stage clear
  beq :+
  stz a:star_on
  bra @done
: ldx #0
@look:
  lda a:$0202,x
  cmp #$22
  bne @next
  lda a:$0201,x
  and #$F9
  cmp #$E1
  bne @next
  lda a:$0200,x
  cmp #$EF
  bcs @next
  lda #30                   ; they may drop out when all sprites are in use
  sta a:star_on
  bra @done
@next:
  inx
  inx
  inx
  inx
  cpx #256
  bne @look
  lda a:star_on
  beq @done
  dec a:star_on
@done:
  rep #$20
  .a16
  rts

; Does one of the 15 shots at $03E2 (column, line; line 0 = none) hit the thing at $28, $29?
; Carry set: yes, and the shot is gone. The game asks this for every enemy, and nearly all
; of the 15 are empty, so those are passed over quickly. Otherwise as in the game.
  .a8
  .i8
hits:
  .repeat 15, k
  lda a:$03E3 + k * 2
  beq :+
  ldy #k * 2
  clc
  jsr @near
  bcc :+
  rts
:
  .endrepeat
  ldy #$1E
  clc
  rts
@near:
  lda $28                   ; columns less than 12 apart?
  adc #$0C                  ; carry is clear
  sec
  sbc a:$03E2,y
  cmp #$18
  bcs @no
  lda $29
  sec
  sbc a:$03E3,y
  adc #$20
  cmp #$28
  bcs @no
  lda #0
  sta a:$03E3,y
  lda #$FF
  sec
  rts
@no:
  clc
  rts

; A dying boss bends the picture: a new horizontal scroll on every second line. The game
; does one with each interrupt, 80 in a picture. Do them all in the first one, and have
; the next interrupt come after the last. Carry clear: do it the game's way.
; $A3 = lines to go, $03C2 = 32 steps of the wave, $B5 = where it starts.
  .a8
  .i8
wave:
  lda busy                  ; the first step is set up between pictures
  beq @slow
  lda $A3
  lsr
  bcs @slow
  cmp #2
  bcs :+
@slow:
  lda #1                    ; what this call replaced
  sta a:LATCH
  clc
  rts
: sta a:t2                  ; steps
  stz a:t2+1
  adc $B5                   ; carry is set: one too many
  dec
  sta a:t1                  ; number of the next one, downwards
  stz a:t1+1
  ldx $A3
  dex
  stx a:LATCH
  stz $A3
  lda #$34
  sta $A4
  lda #$F4
  sta $A5
  jsr irq_on
  rep #$30
  .a16
  .i16
  stz a:t4                  ; which of two maps side by side
  lda a:MIRROR
  lsr
  bcs :+
  lda a:ptr_t
  and #$0400
  beq :+
  lda #$0100
  sta a:t4
: lda a:s_wrap
  sec
  sbc #CROP
  beq :+
  bpl :++
: lda #$7FFF
: sta a:t5
  lda a:cur
  sec
  sbc #CROP
  sta a:t3                  ; line on screen
  ldx a:s_ptr
@step:
  lda a:t3
  bpl :+
  inc                       ; its second line may be the first that shows
  bmi @next
: cmp a:t5                  ; the map's end: see `wrap`
  bcc :+
  pha
  lda a:s_v
  clc
  adc #16
  and #$01FF
  sta a:s_v
  lda a:s_wrap
  adc #240
  sta a:s_wrap
  lda #$7FFF
  sta a:t5
  pla
: tay
  sec
  sbc a:s_line
  beq :+
  sep #$20
  .a8
  sta a:0,x
  rep #$20
  .a16
  txa
  clc
  adc #5
  tax
: sty a:s_line
  lda a:t1
  and #$001F
  tay
  lda a:$03C2,y
  clc
  adc $9C
  and #$00FF
  ora a:t4
  sta a:s_h
  sta a:1,x
  lda a:s_v
  sta a:3,x
@next:
  inc a:t3
  inc a:t3
  dec a:t1
  dec a:t2
  beq @last
  ; the rest in one go, if the picture's first line and the map's end are not among them
  lda a:t3
  beq @step
  bmi @step
  lda a:t2
  asl
  adc a:t3
  cmp a:t5
  bcc :+
  jmp @step
: sta a:t3
  dec
  dec
  sta a:s_line
  sep #$20
  .a8
  lda #2
  sta a:0,x
  rep #$20
  .a16
@quick:
  txa
  clc
  adc #5
  tax
  lda #2
  sta a:0,x
  lda a:t1
  and #$001F
  tay
  lda a:$03C2,y
  adc $9C
  and #$00FF
  ora a:t4
  sta a:1,x
  lda a:s_v
  sta a:3,x
  dec a:t1
  dec a:t2
  bne @quick
  lda a:1,x
  sta a:s_h
@last:
  stx a:s_ptr
  sep #$20
  .a8
  lda #1
  sta a:0,x
  stz a:5,x
  lda a:s_h
  sep #$10
  .i8
  jsr scroll_a
  lda $B2
  jsr scroll_a
  lda #$FF                  ; nothing left to do for this line
  sta a:cur
  sec
  rts
  .a16
  .i16

; The picture from line `cur` on: scroll, tile map, graphics banks, layers.
split:
  lda a:chr_reg             ; do the sprites' graphics change here?
  cmp a:top_reg
  beq :+
  lda a:hud_new
  bne :+
  lda a:cur
  sta a:hud_new
  .repeat 3, k
  lda a:chr_reg + k * 2
  sta a:hud_reg + k * 2
  .endrepeat
: lda a:cur
  sec
  sbc #CROP
  bpl :+
  lda #0
: cmp #224
  bcc :+
  rts
: sta a:top
  ; horizontal scroll
  lda a:ptr_t
  and #$001F
  asl
  asl
  asl
  sta a:t1
  lda a:fine_x
  and #$0007
  ora a:t1
  sta a:t1
  lda a:MIRROR
  lsr
  bcs :+
  lda a:ptr_t
  and #$0400
  beq :+
  lda a:t1
  ora #$0100
  sta a:t1
: ; vertical scroll, if it was set
  lda a:v_set
  and #$00FF
  beq @keep
  lda a:ptr_v
  and #$7000
  xba
  lsr
  lsr
  lsr
  lsr
  sta a:t2
  lda a:ptr_v
  and #$03E0
  lsr
  lsr
  ora a:t2                  ; row of the map on line cur
  sta a:t2
  lda a:cur
  clc
  adc #240
  sec
  sbc a:t2
  sta a:t3                  ; line where the 30 rows end
  cmp #CROP + 1             ; or above the screen's first line
  bcs :+
  adc #240
  sta a:t3
  lda a:t2
  adc #16
  sta a:t2
: lda a:MIRROR
  lsr
  bcc :+
  lda a:ptr_v
  and #$0800
  beq :+
  lda a:t2
  clc
  adc #$0100
  sta a:t2
: lda a:t2
  clc
  adc #CROP - 1
  sec
  sbc a:cur
  and #$01FF
  sta a:t2
  bra @scroll
@keep:
  jsr wrap                  ; may have passed the end of the map meanwhile
  lda a:s_v
  sta a:t2
  lda a:s_wrap
  sta a:t3
  bra @add
@scroll:
  jsr wrap
@add:
  lda a:t3
  sta a:s_wrap
  jsr add_scroll
  ; background graphics
  jsr find_set              ; X = set
  txa
  lsr
  php
  clc
  adc #$73                  ; and those of the stars
  ldx a:$00A4               ; this routine of the game sets them so late in the line
  cpx #$F76B                ; that they count from the next one
  bne :+
  inc a:top
: ldx #2
  jsr add_byte
  ldx a:$00A4
  cpx #$F76B
  bne :+
  dec a:top
:
  plp
  lda a:MIRROR
  and #$0001
  inc                       ; side by side = 1, one above the other = 2
  bcc :+
  ora #$0008
: ora #$0020
  ldx #0
  jsr add_byte
  ; layers
  lda a:MASK
  and #$0018
  lsr
  lsr
  lsr
  tax
  lda f:layers,x
  and #$00FF
  cmp #$0010                ; the stars are behind it all, down to the ground
  bcc :+
  ldx a:top
  cpx #STAR_END
  bcs :+
  ldx a:star_on-1
  cpx #$0100
  bcc :+
  ora #$000E
: ldx #4
  jsr add_byte
  inc a:region
  rts

layers: .byte $00, $01, $10, $11

; The Famicom's maps have 30 rows, these have 32: skip two at the end of the map.
wrap:
  lda a:s_wrap
  sec
  sbc #CROP
  bmi @no
  beq @no
  cmp #224
  bcs @no
  cmp a:top
  bcs @no
  cmp a:s_line
  bcc @no
  tax
  lda a:top
  pha
  lda a:t1
  pha
  lda a:t2
  pha
  stx a:top
  lda a:s_h
  sta a:t1
  lda a:s_v
  clc
  adc #16
  and #$01FF
  sta a:t2
  lda a:s_wrap
  clc
  adc #240
  sta a:s_wrap
  jsr add_scroll
  pla
  sta a:t2
  pla
  sta a:t1
  pla
  sta a:top
@no:
  rts

; Row for the scroll table: t1 = horizontal, t2 = vertical, from line top.
add_scroll:
  ldx a:s_ptr
  lda a:top
  sec
  sbc a:s_line
  beq @set
@long:
  cmp #128
  bcc @close
  pha
  sep #$20
  .a8
  lda #127
  sta a:0,x
  rep #$20
  .a16
  inx
  inx
  inx
  inx
  inx
  jsr @old
  pla
  sec
  sbc #127
  bra @long
@close:
  sep #$20
  .a8
  sta a:0,x
  rep #$20
  .a16
  inx
  inx
  inx
  inx
  inx
@set:
  lda a:t1
  sta a:s_h
  lda a:t2
  sta a:s_v
  lda a:top
  sta a:s_line
  stx a:s_ptr
  jsr @old
  sep #$20
  .a8
  lda #1
  sta a:0,x
  stz a:5,x
  rep #$20
  .a16
  rts
@old:
  lda a:s_h
  sta a:1,x
  lda a:s_v
  sta a:3,x
  rts

; A = value for byte table X (0, 2, 4) from line top.
add_byte:
  cmp a:b_val,x
  bne :+
  rts
: pha
  ldy a:b_ptr,x
  lda a:b_val,x
  cmp #$FFFF
  beq @set
  lda a:top
  sec
  sbc a:b_line,x
  beq @set
@long:
  cmp #128
  bcc @close
  sbc #127
  pha
  sep #$20
  .a8
  lda #127
  sta a:0,y
  lda a:b_val,x
  iny
  iny
  sta a:1,y
  rep #$20
  .a16
  pla
  bra @long
@close:
  sep #$20
  .a8
  sta a:0,y
  rep #$20
  .a16
  iny
  iny
@set:
  tya
  sta a:b_ptr,x
  lda a:top
  sta a:b_line,x
  pla
  sta a:b_val,x
  sep #$20
  .a8
  sta a:1,y
  lda #1
  sta a:0,y
  lda #0
  sta a:2,y
  rep #$20
  .a16
  rts

; X = background set holding the graphics banks of registers 2-5; loads what is missing.
find_set:
  lda a:region
  and #$0007
  tax
  lda a:set_last,x
  and #$00FF
  tax
  lda a:chr_reg+2
  cmp a:set_key,x
  bne :+
  lda a:chr_reg+4
  cmp a:set_key+2,x
  bne :+
  jmp @found
: ldx #0
@look:
  lda a:chr_reg+2
  cmp a:set_key,x
  bne :+
  lda a:chr_reg+4
  cmp a:set_key+2,x
  bne :+
  jmp @found
: inx
  inx
  inx
  inx
  cpx #32
  bne @look
  ; take the one that has most of these banks already, not one that is on screen
  stz a:b_pass
@pass:
  lda #$00FF
  sta a:b_miss
  ldx #7
@set:
  lda a:set_use,x
  ldy a:b_pass
  bne :+
  ora a:set_old,x
: and #$00FF
  bne @no
  txa
  asl
  asl
  tay
  stz a:b_n
  sep #$20
  .a8
  .repeat 4, w
  lda a:set_key+w,y
  cmp a:chr_reg+2+w
  beq :+
  inc a:b_n
:
  .endrepeat
  rep #$20
  .a16
  lda a:b_n
  cmp a:b_miss
  bcs @no
  sta a:b_miss
  stx a:b_set
  cmp #2                    ; one bank to send: it does not get better
  bcc @best
@no:
  dex
  bpl @set
  lda a:b_miss
  cmp #$00FF
  bne @best
  lda a:b_pass              ; none free: then one that is on screen
  inc a:b_pass
  cmp #1
  bcc @pass
  stz a:b_set
@best:
  ldx a:b_set
@take:
  stx a:t4
  txa
  asl
  asl
  tax
  .repeat 4, w
  lda a:chr_reg+2+w
  eor a:set_key+w,x
  and #$00FF
  beq :+
  lda a:chr_reg+2+w
  and #$00FF
  pha
  lda a:t4                  ; word address: $3000 + set * $800 + window * $200
  xba
  asl
  asl
  asl
  clc
  adc #$3000 + w * $200
  jsr enqueue
: 
  .endrepeat
  lda a:chr_reg+2
  sta a:set_key,x
  lda a:chr_reg+4
  sta a:set_key+2,x
@found:
  lda a:region
  and #$0007
  tay
  sep #$20
  .a8
  txa
  sta a:set_last,y
  rep #$20
  .a16
  txa
  lsr
  lsr
  tax
  sep #$20
  .a8
  lda #1
  sta a:set_use,x
  rep #$20
  .a16
  rts

; A = target word address (sprites: bit 15 set), bank number on the stack. Keeps X.
enqueue:
  ldy a:q_in
  sta a:queue+2,y
  lda 3,s
  sta a:queue,y
  tya
  clc
  adc #4
  and #Q_SIZE - 1
  sta a:q_in
  pla                       ; drop the number from under the return address
  sta 1,s
  rts

; ---- sprites ----

; Work out the sprites from the game's list at $0200. Each Famicom sprite is a pair of
; tiles; the pairs in use are kept in video memory and only new ones are sent.
; Many in a row are alike, such as the links of a chain, so what was worked out for one
; goes for the next ones too, and for each tile it is done once in a frame.
.macro place                ; 16-bit, data bank $7F, direct page $0200
  lda a:.loword(S_UPPER)
  sta a:.loword(OAM)+2,y
  lda a:.loword(S_LOWER)
  sta a:.loword(OAM)+6,y
  sep #$21                  ; with carry
  .a8
  lda z:3,x
  sta a:.loword(OAM),y
  sta a:.loword(OAM)+4,y
  lda z:0,x
  sbc #CROP - 1
  sta a:.loword(OAM)+1,y
  clc
  adc #8
  sta a:.loword(OAM)+5,y
  rep #$20
  .a16
.endmacro
.macro words                ; A = slot, to the words for both halves
  sta a:.loword(S_LOWER)
  lda z:2,x
  and #$00FF
  phx
  tax
  lda f:attributes,x
  plx
  and #$00FF
  xba
  ora a:.loword(S_LOWER)
  bit #$8000                ; upside down: the halves change places
  beq :+
  inc
: sta a:.loword(S_UPPER)
  eor #$0001
  sta a:.loword(S_LOWER)
  ldy a:.loword(S_Y)
.endmacro
sprites:
  .repeat 3, k
  lda a:top_reg + k * 2
  cmp f:W_OLD + k * 2
  bne @changed
  lda a:hud_reg + k * 2
  cmp f:W_OLD + 6 + k * 2
  bne @changed
  .endrepeat
  lda a:stamp
  dec
  bne :+                    ; 0 = never
  dec
: sta f:S_PREV
  jmp @same
@changed:
  lda #$FFFF
  sta f:S_PREV
  .repeat 3, k
  lda a:top_reg + k * 2
  sta f:W_OLD + k * 2
  lda a:hud_reg + k * 2
  sta f:W_OLD + 6 + k * 2
  .endrepeat
  ldx #30
@window:                    ; mapper register -> number of the quarter's first pair
  txa
  and #$000E
  phx
  tax
  lda f:window_reg,x
  tay
  plx
  cpx #16
  bcs :+
  lda a:top_reg,y
  bra :++
: lda a:hud_reg,y
: and #$00FF
  cpy #2
  bcs @one
  lsr                       ; registers 0 and 1 hold two banks each
  asl
  pha
  txa
  lsr
  and #$0001
  ora 1,s
  sta 1,s
  pla
@one:
  xba
  lsr
  lsr
  sta f:win,x               ; bank * 64
  dex
  dex
  bpl @window
@same:
  lda a:hud
  dec
  sta a:t5
  sec
  sbc #8
  bcs :+
  lda #0
: sta f:S_ZONE
  lda a:stamp
  sta f:S_STAMP
  lda a:t5
  sta f:S_LINE
  pea $7F7F
  plb
  plb
  lda #$0200
  tcd
  lda z:1
  eor #$FFFF
  sta a:.loword(S_LAST)     ; nothing worked out yet
  jsl SPRITES
  lda #0
  tcd
  phk
  plb
  rts

; Called from sprites.s.
find_far:
  lda #0
  jsr one_tile
  rtl
; Sprite X / 4, to Y in the sprite memory, near the score: other graphics may count there,
; and the score may hide a half. A = its line.
low_far:
  sty a:.loword(S_Y)
  sta a:.loword(S_LOWER)
  lda z:1,x
  and #$00FF
  asl
  asl
  tay
  lda a:.loword(S_LOWER)
  cmp a:.loword(S_LINE)
  lda #0
  bcc :+
  lda #$0010
: jsr one_tile
  lda #0
  sta a:.loword(T_STAMP),y
  lda a:.loword(T_SLOT),y
  words
  place
  lda z:0,x
  and #$00FF
  cmp a:.loword(S_LINE)
  bcs :+
  adc #8
  cmp a:.loword(S_LINE)
  bcc :+
  lda #$F000
  sta a:.loword(OAM)+4,y
: lda z:5,x                 ; the next sprite must look for itself
  eor #$FFFF
  sta a:.loword(S_LAST)
  rtl

; Find the graphics of tile Y / 4 and put its slot into T_SLOT. A = $10 below the line
; where the banks change. Keeps X and Y. Data bank and direct page as in `sprites`.
one_tile:
  phx
  phy
  pha
  lda #0
  tcd
  phk
  plb
  lda 3,s
  lsr
  lsr
  sta a:t2
  lsr                       ; odd tiles come from the other half
  and #$0060
  php
  lsr
  lsr
  lsr
  lsr
  plp
  bcc :+
  ora #$0008
: ora 1,s
  tax
  lda a:t2
  and #$003E
  ora f:win,x
  asl
  tax
  lda f:CACHE,x
  bmi :+
  jsr fetch
: and #$01FF
  sta a:t3
  tax
  lda a:stamp
  sta f:USED,x
  pla
  lda 1,s
  tax
  lda a:stamp
  sta f:T_STAMP,x
  lda a:t3
  sta f:T_SLOT,x
  pea $7F7F
  plb
  plb
  lda #$0200
  tcd
  ply
  plx
  rts

; X = pair * 2. Give it a slot that this frame does not use, and queue its graphics.
; Returns its tile number + $8000.
fetch:
  stx a:t3
  lda a:o_next
@look:
  inc
  inc
  and #$01FE
  tax
  lda f:USED,x
  beq @take                 ; never used
  cmp a:stamp
  beq @busy
  inc                       ; nor one that the picture on screen uses
  cmp a:stamp
  bne @take
@busy:
  txa
  bra @look
@take:
  stx a:o_next
  lda f:OWNER,x             ; the pair that was there is gone
  phx
  tax
  lda #0
  sta f:CACHE,x
  plx
  lda a:t3
  sta f:OWNER,x
  txa
  ora #$8000
  ldx a:t3
  sta f:CACHE,x
  pha
  ldx a:p_in
  lda a:t3
  sta f:PIECES,x
  lda 1,s
  asl                       ; tile number * 16
  asl
  asl
  asl
  sta f:PIECES+2,x
  txa
  clc
  adc #4
  and #P_SIZE - 1
  sta a:p_in
  pla
  rts

window_reg:                 ; mapper register of each quarter, for even and odd tiles
  .word 2, 3, 4, 5, 0, 0, 1, 1

; ---- vertical blank ----
  .a8
  .i16

; Send everything and show the frame that was written down.
show:
  lda #$80
  sta $2115
  ldx #$1801                ; two registers, to $2118
  stx $4300
  jsr pieces
  jsr graphics
  ldx p_out                 ; A picture without its graphics would have holes: whole
  cpx p_in                  ; ninjas went missing that way.
  bne @hold
  ldx q_out
  cpx q_in
  bne @hold
  jsr line
  ldx #COMMIT
  lda pal_new
  beq :+
  ldx #COMMIT - 6
: stx top
  cpy #225
  bcc @hold
  cpy top
  bcc @commit
@hold:
  lda #1
  sta held
  rts
@commit:
  stz ready
  ; sprites
  ldx #0
  stx $2102
  ldx #$0400                ; one register, to $2104
  stx $4300
  ldx #.loword(OAM)
  stx $4302
  lda #^OAM
  sta $4304
  ldx #512
  stx $4305
  lda #1
  sta $420B
  lda pal_new
  beq :+
  jsr colours
: 
  ; tables
  ldx #$0D03                ; scroll: $210D twice, $210E twice
  stx $4320
  ldx #$0700                ; $2107
  stx $4330
  ldx #$0B00                ; $210B
  stx $4340
  ldx #$2C00                ; $212C
  stx $4350
  rep #$20
  .a16
  lda buf
  clc
  adc #SCROLL
  sta $4322
  lda buf
  beq :+
  lda #$0180
: clc
  adc #BYTES
  sta $4332
  adc #$0080
  sta $4342
  adc #$0080
  sta $4352
  ; the stars fall 1/4, 1/2 and 1 1/2 pixels a frame
  lda star_t
  lsr
  sta top
  lsr
  sep #$20
  .a8
  eor #$FF
  sta $2110
  stz $2110
  lda top
  eor #$FF
  sta $2112
  stz $2112
  clc
  lda top
  adc star_t
  eor #$FF
  sta $2114
  stz $2114
  rep #$20
  .a16
  ; the map may wrap after the last split
  lda #224
  sta top
  jsr wrap
  sep #$20
  .a8
  stz $4324
  stz $4334
  stz $4344
  stz $4354
  lda #$3C
  sta hdma
  ldx #$1801
  stx $4300
  jmp rows

line:                       ; Y = the line now
  lda $213F
  lda $2137
  lda $213D
  xba
  lda $213D
  and #1
  xba
  tay
  rts

colours:
  stz pal_new
  stz $2121
  ldy #0
@back:
  lda pal,y
  jsr @send
  iny
  cpy #16
  bne @back
  lda #$80
@group:
  sta $2121
  pha
: lda pal,y
  jsr @send
  iny
  tya
  and #3
  bne :-
  pla
  clc
  adc #16
  cpy #32
  bne @group
  ; the extra stars have the colours of the game's; the far ones are a quarter backdrop
  rep #$20
  .a16
  ldy #33
  lda pal+24+1
  jsr @star
  ldy #34
  lda pal+24+3
  jsr @star
  sep #$20
  .a8
  rts
@star:
  .a16
  and #$003F
  asl
  tax
  lda f:rgb,x
  sta t1                    ; its colour
  lda pal
  and #$003F
  asl
  tax
  lda t1
  and #$7BDE
  sta t2
  lda f:rgb,x
  and #$7BDE
  clc
  adc t2
  lsr
  and #$7BDE
  clc
  adc t2
  lsr
  pha
  sep #$20
  .a8
  tya
  sta $2121
  pla
  sta $2122
  pla
  sta $2122
  rep #$20
  .a16
  tya
  clc
  adc #32
  jsr @solid
  tya
  clc
  adc #64
@solid:
  sep #$20
  .a8
  sta $2121
  lda t1
  sta $2122
  lda t1+1
  sta $2122
  rep #$20
  .a16
  rts
@send:
  .a8
  rep #$20
  .a16
  and #$003F
  asl
  tax
  lda f:rgb,x
  sep #$20
  .a8
  sta $2122
  xba
  sta $2122
  rts

; Changed rows of the tile maps, as many as fit.
rows:
  lda #$7E
  sta $4304
  ldx #0
@look:
  ldy dirty,x
  bne @two
@next:
  inx
  inx
  cpx #64
  bcc @look
  rts
@two:
  lda dirty,x
  beq :+
  jsr @send
  bcs @full
: lda dirty+1,x
  beq @next
  inx
  jsr @send
  dex
  bcc @next
@full:
  rts
@send:
  jsr line
  cpy #LAST_LINE - 3
  bcs @end
  cpy #225
  bcc @end2
  stz dirty,x
  rep #$20
  .a16
  txa
  asl
  asl
  asl
  asl
  asl
  pha
  ora #$2000
  sta $2116
  pla
  asl
  ora #$2000
  sta $4302
  pha
  lda #64
  sta $4305
  sep #$20
  .a8
  lda #1
  sta $420B
  rep #$20
  .a16
  txa
  asl
  asl
  asl
  asl
  asl
  ora #$2800
  sta $2116
  pla
  ora #$1000
  sta $4302
  lda #64
  sta $4305
  sep #$20
  .a8
  lda #1
  sta $420B
  clc
  rts
@end2:
  sec
@end:
  rts

; New sprites, while there is time.
pieces:
  ldx p_out
@next:
  cpx p_in
  beq @done
  lda $213F
  lda $2137
  lda $213D
  xba
  lda $213D
  and #1
  xba
  rep #$20
  .a16
  cmp #225
  bcc @done
  cmp #LAST_LINE
  bcs @done
  lda f:PIECES+2,x
  sta $2116
  lda f:PIECES,x            ; 32 bytes a tile, in 32 KB banks
  pha
  and #$07FF
  asl
  asl
  asl
  asl
  ora #$8000
  sta $4302
  lda #64
  sta $4305
  pla
  xba
  and #$00FF
  lsr
  lsr
  lsr
  clc
  adc #OBJ_BANK
  tay
  txa
  clc
  adc #4
  and #P_SIZE - 1
  tax
  sep #$20
  .a8
  tya
  sta $4304
  lda #1
  sta $420B
  bra @next
@done:
  sep #$20
  .a8
  stx p_out
  rts

; Queued background graphics, while there is time.
graphics:
  ldx q_out
@next:
  cpx q_in
  bne :+
  jmp @done
:   lda $213F
  lda $2137
  lda $213D
  xba
  lda $213D
  and #1
  xba
  rep #$20
  .a16
  cmp #225
  bcc @late                 ; the picture has begun
  cmp #LAST_LINE - 6        ; each takes six lines
  bcc @send
@late:
  sep #$20
  .a8
  jmp @done
@send:
  rep #$20
  .a16
  lda queue+2,x
  sta $2116
  lda queue,x
  and #$001F
  xba
  asl
  asl
  ora #$8000
  sta $4302
  lda #$0400
  sta $4305
  lda queue,x
  lsr
  lsr
  lsr
  lsr
  lsr
  clc
  adc #CHR_BANK
  sep #$20
  .a8
  sta $4304
  lda #1
  sta $420B
  rep #$20
  .a16
  txa
  clc
  adc #4
  and #Q_SIZE - 1
  tax
  sep #$20
  .a8
  jmp @next
@done:
  stx q_out
  rts

; ---- start ----

start:
  clc
  xce
  sei
  rep #$30
  .a16
  .i16
  ldx #STACK
  txs
  lda #0
  tcd
  sep #$20
  .a8
  phk
  plb
  lda #$80
  sta $2100
  stz $4200
  stz $420B
  stz $420C
  lda #1
  sta $420D                 ; fast ROM
  ; clear the registers and the memory
  ldx #$2101
: stz a:0,x
  inx
  cpx #$2134
  bne :-
  lda #$80
  sta $2115
  lda #$FF
  sta $4201
  ldx #0
  stx $2181
  stz $2183
  ldx #$8008                ; from a zero byte, to $2180
  stx $4300
  ldx #.loword(zero)
  stx $4302
  phk
  pla
  sta $4304
  ldx #0
  stx $4305
  lda #1
  sta $420B
  sta $420B
  ldx #0
  stx $2116
  ldx #$1809
  stx $4300
  ldx #.loword(zero)
  stx $4302
  ldx #0
  stx $4305
  sta $420B
  ldx #$1801                ; the extra stars
  stx $4300
  ldx #STARS & $FFFF
  stx $4302
  lda #STARS >> 16
  sta $4304
  ldx #$2000
  stx $4305
  ldx #$7000
  stx $2116
  lda #1
  sta $420B
  lda #$70
  sta $2108
  lda #$74
  sta $2109
  lda #$78
  sta $210A
  lda #$77
  sta $210C
  ldx #0                    ; high table of the sprites: all small, on screen
  stx $2102
  ldx #544
: stz $2104
  dex
  bne :-
  stz $2105                 ; mode 0
  stz $2101                 ; 8 x 8 sprites, graphics from $0000
  ldx #$3F
  lda #1
: sta dirty,x
  dex
  bpl :-
  ldx #$1FFE                ; the second copy of the maps uses tiles 256-511
: cpx #$1000
  bcc :+
  lda #1
  sta f:MAP+1,x
  dex
  dex
  bra :-
: rep #$20
  .a16
  lda #$FFFF
  ldx #$1E
: sta set_key,x
  dex
  dex
  bpl :-
  ldx #510
  lda #$F0F0
: sta OAM,x
  dex
  dex
  bpl :-
  lda #$FFFF                ; nothing is worked out yet
  sta f:W_OLD
  lda a:$4372               ; from the sound player: go to the title at once
  stz a:$4372
  cmp #$5A
  bne :+
  sta a:to_title
: jsl AUDIO
  rep #$30
  ldx #$01FF
  txs
  sep #$30
  .a8
  .i8
  lda #$80
  sta $4200
  lda #0
  ldx #0
  ldy #0
  jml $80FE50
zero: .byte 0

.include "data.inc"

.a8
.i8
vec_nmi: jml $800000 + .loword(nmi)
vec_irq: jml $800000 + .loword(irq)
