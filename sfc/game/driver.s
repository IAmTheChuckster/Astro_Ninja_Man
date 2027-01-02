; The songs' copy of the game's sound driver, in a bank of its own. build.py moved its
; memory: $06D8-$07FF to $0B80 and its zero page to DRIVER_ZP.
.p816
.smart -
DRIVER_ZP = $0D00
DATA_BANK = $09E2
MAP_SEL   = $09E3
DMC_BANK  = $09E4
target    = $09E0

.segment "DRIVER"
  .incbin "driver.bin"          ; $8000-$9FFF

; $A000: in place of a write to the mapper. A = PRG bank.
.a8
.i8
mapper:
  php
  pha
  lda a:MAP_SEL
  cmp #$C7
  bne @samples
  pla
  pha
  and #$3F
  ora #$80
  pha
  plb                           ; song data is read through the data bank
  sta a:DATA_BANK
  pla
  plp
  rts
@samples:
  pla
  sta a:DMC_BANK
  plp
  rts

; Called with JSL from the sound code.
.res $40 - (* - mapper), $EA
  php
  phb
  phd
  pea DRIVER_ZP
  pld
  sep #$30
  pha
  lda a:DATA_BANK
  ora #$80
  pha
  plb
  pla
  jsr @go
  pld
  plb
  plp
  rtl
@go:
  jmp (target)
