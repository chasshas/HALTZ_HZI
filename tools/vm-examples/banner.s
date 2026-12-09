; BANNER: a running sign of big LED-dot letters on the tile layer. Every character of the
; font (8 x 8 pixels) becomes 4 x 4 tiles; a tile is 2 x 2 dots, so 16 tile patterns cover
; every case (the program makes them itself at the start). The GPU scrolls the 512-pixel
; tile map (TILE_SCROLL) and the program only writes the next column of 4 tiles before it
; comes into view: very little work for the CPU and the link. The sign also bobs up and down
; (SINCOS). Type a new message and press Enter; the knob sets the speed. Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/banner.s
;   build-sim/hzsim tools/vm-examples/banner.hzp

        .title  "BANNER"

LAYERS_TILES_TEXT = 0x0A
BAND_ROW   = 5              ; the sign: tile rows 5-8 (y 80..143)
DOTS       = 16             ; patterns 16..31: the 2 x 2 dot tiles (bit 0 top left, 1 top
                            ; right, 2 bottom left, 3 bottom right lit)
AHEAD      = 336            ; write columns up to this far right of the screen's left edge
IN_ROW     = 22             ; the typing line
IN_MAX     = 36
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_BACKSPACE = 0x2A
LED_FADE   = 4

start:  sys     GFX_INIT
        movi8   r0, LAYERS_TILES_TEXT
        sys     LAYERS
        call    make_dots
        movi8   r4, 1           ; colours of banks 1..7
        movi    r5, bank_colours
pal:    mov     r0, r4
        shlq    r0, 4
        inc     r0
        mov     r1, r5
        movi8   r2, 2
        sys     PALETTE
        addq    r5, 4
        inc     r4
        cmpq    r4, 7
        bls     pal
        movi8   r0, 0           ; the whole band: unlit dots (bank 7)
        movi8   r1, BAND_ROW
        movi8   r2, 32
        movi8   r3, 4
        movi    r4, DOTS | 0x0700
        sys     TILE_FILL
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi    r0, help_text
        sys     PRINT
        movi8   r0, 1
        movi8   r1, IN_ROW
        sys     LOCATE
        movi    r0, 0x0001
        sys     COLOR
        movi    r0, default_text
        movi    r1, msg
        call    copy_msg
        movi8   r0, 20          ; the screen's 20 columns stay dark: the text comes in
        sta     r0, [wcol]      ; from the right

frame:  call    input
        sys     KNOB            ; 1..4 pixels a frame
        shrq    r0, 6
        inc     r0
        lda     r1, [sx]
        add     r1, r0
        sta     r1, [sx]
fill:   lda     r0, [wcol]      ; the next column is less than AHEAD pixels ahead: write it
        shlq    r0, 4
        lda     r1, [sx]
        sub     r0, r1
        cmpi    r0, AHEAD
        bge     scroll
        call    column
        lda     r0, [wcol]
        inc     r0
        sta     r0, [wcol]
        bra     fill
scroll: lda     r0, [angle]     ; bob: sy = 8 sin(angle)
        addi    r0, 900
        sta     r0, [angle]
        sys     SINCOS
        sarq    r0, 11
        mov     r1, r0
        lda     r0, [sx]
        sys     TILE_SCROLL
        sys     FRAME
        jmp     frame

quit:   movi8   r0, 0
        sys     EXIT

; column: the next column of 4 tiles (map column wcol % 32) from the letter being shown.
column: push    r4, r5, r6, r7
        lda     r0, [dot_col]
        cmpq    r0, 0
        bne     co_draw
        call    next_letter
co_draw:
        lda     r6, [dot_col]       ; the dot columns 2 sub and 2 sub + 1
        shlq    r6, 1
        movi8   r5, 0x80        ; r5 = left mask, r6 = right mask
        shr     r5, r6
        mov     r6, r5
        shrq    r6, 1
        lda     r7, [glyph]     ; two font rows a tile row
        movi8   r4, 0           ; tile row
co_row: ldb     r2, [r7]        ; top dots
        ldb     r3, [r7+1]      ; bottom dots
        movi8   r0, 0           ; combo
        tst     r2, r5
        beq     co_1
        ori     r0, 1
co_1:   tst     r2, r6
        beq     co_2
        ori     r0, 2
co_2:   tst     r3, r5
        beq     co_4
        ori     r0, 4
co_4:   tst     r3, r6
        beq     co_8
        ori     r0, 8
co_8:   addi    r0, DOTS
        lda     r1, [bank]
        shlq    r1, 8
        or      r0, r1
        push    r4, r5, r6
        mov     r1, r4          ; TILE_FILL x, y, 1, 1, entry
        addq    r1, BAND_ROW
        mov     r4, r0
        lda     r0, [wcol]
        andi    r0, 31
        movi8   r2, 1
        movi8   r3, 1
        sys     TILE_FILL
        pop     r4, r5, r6
        addq    r7, 2
        inc     r4
        cmpq    r4, 4
        bcs     co_row
        lda     r0, [dot_col]
        inc     r0
        andi    r0, 3
        sta     r0, [dot_col]
        pop     r4, r5, r6, r7
        ret

; next_letter: glyph and bank for the next character of the message (a new message waiting
; starts here, at a letter boundary).
next_letter:
        lda     r0, [new_msg]
        cmpq    r0, 0
        beq     nl_char
        movi8   r0, 0
        sta     r0, [new_msg]
        sta     r0, [msg_pos]
        movi    r0, next_msg
        movi    r1, msg
        call    copy_msg
nl_char:
        lda     r1, [msg_pos]
        movi    r0, msg
        add     r0, r1
        ldb     r0, [r0]
        cmpq    r0, 0
        bne     nl_have
        movi8   r1, 0           ; the end: from the start
        movi    r0, msg
        ldb     r0, [r0]
nl_have:
        inc     r1
        sta     r1, [msg_pos]
        cmpi8   r0, 0x20        ; outside the font: '?'
        bcs     nl_bad
        cmpi8   r0, 0x7F
        bcs     nl_ok
nl_bad: movi8   r0, '?'
nl_ok:  addi    r0, -0x20
        shlq    r0, 3
        addi    r0, font
        sta     r0, [glyph]
        lda     r0, [bank]      ; the next colour, 1..7
        inc     r0
        cmpq    r0, 7
        bls     nl_bank
        movi8   r0, 1
nl_bank:
        sta     r0, [bank]
        push    r4, r5          ; the RGB LED fades to it
        dec     r0
        mov     r3, r0
        shlq    r0, 1
        add     r3, r0          ; x 3
        addi    r3, bank_leds
        ldb     r1, [r3]
        ldb     r2, [r3+1]
        ldb     r3, [r3+2]
        movi8   r0, LED_FADE
        movi8   r4, 150
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        ret

; copy_msg: the string at r0 to r1, then three spaces (a gap before it starts again).
copy_msg:
cm_loop:
        ldb     r2, [r0]
        cmpq    r2, 0
        beq     cm_end
        stb     r2, [r1]
        inc     r0
        inc     r1
        bra     cm_loop
cm_end: movi8   r2, ' '
        stb     r2, [r1]
        stb     r2, [r1+1]
        stb     r2, [r1+2]
        movi8   r2, 0
        stb     r2, [r1+3]
        ret

; input: typed characters go to the typing line; Enter makes them the next message.
input:  sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        bne     in_have
        ret
in_have:
        cmpi8   r1, KEY_ESCAPE
        bne     in_key
        jmp     quit
in_key: cmpi8   r1, KEY_ENTER
        beq     in_enter
        cmpi8   r1, KEY_BACKSPACE
        beq     in_back
        cmpi8   r0, 0x20        ; printable only
        bcs     input
        cmpi8   r0, 0x7F
        bcc     input
        lda     r2, [in_len]
        cmpi8   r2, IN_MAX
        bcc     input
        mov     r3, r2
        addi    r3, inp
        stb     r0, [r3]
        inc     r2
        sta     r2, [in_len]
        sys     PUTC
        movi8   r0, 2           ; a click
        movi8   r1, 1
        sys     SFX
        jmp     input
in_back:
        lda     r2, [in_len]
        cmpq    r2, 0
        beq     in_again
        dec     r2
        sta     r2, [in_len]
        call    in_locate
        movi8   r0, ' '
        sys     PUTC
        call    in_locate
        jmp     input
in_enter:
        lda     r2, [in_len]
        cmpq    r2, 0
        beq     in_again
        addi    r2, inp         ; end the text
        movi8   r0, 0
        stb     r0, [r2]
        movi    r0, inp
        movi    r1, next_msg
        call    copy_msg
        movi8   r0, 1
        sta     r0, [new_msg]
        movi8   r0, 0
        sta     r0, [in_len]
        movi8   r0, 0           ; clear the typing line
        movi8   r1, IN_ROW
        sys     LOCATE
        movi    r0, blank_text
        sys     PRINT
        call    in_locate
        movi8   r0, 3           ; ok sound
        movi8   r1, 1
        sys     SFX
        jmp     input
in_again:
        jmp     input

in_locate:
        lda     r0, [in_len]
        inc     r0
        movi8   r1, IN_ROW
        sys     LOCATE
        ret

; make_dots: patterns 16..31. A quarter of a tile is one dot (6 x 6 in 8 x 8): lit = colour 1,
; unlit = colour 2 (the same row of nibbles shifted left by one bit).
make_dots:
        push    r4, r5, r6
        movi8   r4, 0           ; combo
md_combo:
        movi    r5, pbuf
        movi8   r6, 0           ; pixel row 0..15
md_row: mov     r0, r6          ; the dot's row: 4 bytes
        andi    r0, 7
        shlq    r0, 2
        addi    r0, dot_rows
        mov     r2, r4          ; the two quarters of this row: bits 0 and 1
        cmpi8   r6, 8
        bcs     md_top
        shrq    r2, 2
md_top: mov     r3, r2          ; left: lit = no shift, unlit = 1
        andi    r3, 1
        xori    r3, 1
        call    md_half
        mov     r3, r2          ; right
        shrq    r3, 1
        andi    r3, 1
        xori    r3, 1
        call    md_half
        inc     r6
        cmpi8   r6, 16
        bcs     md_row
        mov     r0, r4
        addi    r0, DOTS
        movi    r1, pbuf
        sys     PATTERN_LOAD
        inc     r4
        cmpi8   r4, 16
        bcs     md_combo
        pop     r4, r5, r6
        ret
; md_half: 4 bytes from r0 shifted left by r3 bits, to r5 (r5 moves on).
md_half:
        ldb     r1, [r0]
        shl     r1, r3
        stb     r1, [r5]
        ldb     r1, [r0+1]
        shl     r1, r3
        stb     r1, [r5+1]
        ldb     r1, [r0+2]
        shl     r1, r3
        stb     r1, [r5+2]
        ldb     r1, [r0+3]
        shl     r1, r3
        stb     r1, [r5+3]
        addq    r5, 4
        ret

sx:         .word 0
wcol:       .word 0
dot_col:    .word 0
glyph:      .word 0
bank:       .word 0
msg_pos:    .word 0
new_msg:    .word 0
angle:      .word 0
in_len:     .word 0
; one dot, 8 x 8 pixels, colour 1 (4 bytes a row)
dot_rows:   .byte 0x00, 0x00, 0x00, 0x00   ; ........
            .byte 0x00, 0x11, 0x11, 0x00   ; ..####..
            .byte 0x01, 0x11, 0x11, 0x10   ; .######.
            .byte 0x01, 0x11, 0x11, 0x10   ; .######.
            .byte 0x01, 0x11, 0x11, 0x10   ; .######.
            .byte 0x01, 0x11, 0x11, 0x10   ; .######.
            .byte 0x00, 0x11, 0x11, 0x00   ; ..####..
            .byte 0x00, 0x00, 0x00, 0x00   ; ........
title_text:   .asciz "\n BANNER"
help_text:    .asciz "   knob: speed   Esc: quit\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n Type a message, then Enter:"
default_text: .asciz "HZI+  HALTZ COMPUTER  *  Hello!"
blank_text:   .asciz "                                        "

; banks 1-7: colour 1 = a lit dot, colour 2 = an unlit dot (RGB565)
bank_colours:
        .word   0xF8C3, 0x2820
        .word   0xFEE3, 0x2920
        .word   0x5FE3, 0x1140
        .word   0x1FF3, 0x0143
        .word   0x1CFF, 0x00C5
        .word   0x58DF, 0x1025
        .word   0xF8DB, 0x2824
; the RGB LED's colour for each bank
bank_leds:
        .byte   255, 25, 25
        .byte   255, 222, 25
        .byte   91, 255, 25
        .byte   25, 255, 156
        .byte   25, 156, 255
        .byte   91, 25, 255
        .byte   255, 25, 222
; the font, characters 0x20-0x7E (from shared/haltz_proto/assets/font8x8.txt): 8 rows
; each, bit 7 = the left column
font:
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ;  
        .byte   0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x10, 0x00   ; !
        .byte   0x28, 0x28, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00   ; "
        .byte   0x28, 0x28, 0x7C, 0x28, 0x7C, 0x28, 0x28, 0x00   ; #
        .byte   0x10, 0x3C, 0x50, 0x38, 0x14, 0x78, 0x10, 0x00   ; $
        .byte   0x60, 0x64, 0x08, 0x10, 0x20, 0x4C, 0x0C, 0x00   ; %
        .byte   0x30, 0x48, 0x50, 0x20, 0x54, 0x48, 0x34, 0x00   ; &
        .byte   0x10, 0x10, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00   ; '
        .byte   0x08, 0x10, 0x20, 0x20, 0x20, 0x10, 0x08, 0x00   ; (
        .byte   0x20, 0x10, 0x08, 0x08, 0x08, 0x10, 0x20, 0x00   ; )
        .byte   0x00, 0x10, 0x54, 0x38, 0x54, 0x10, 0x00, 0x00   ; *
        .byte   0x00, 0x10, 0x10, 0x7C, 0x10, 0x10, 0x00, 0x00   ; +
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x10, 0x20   ; ,
        .byte   0x00, 0x00, 0x00, 0x7C, 0x00, 0x00, 0x00, 0x00   ; -
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x30, 0x00   ; .
        .byte   0x00, 0x04, 0x08, 0x10, 0x20, 0x40, 0x00, 0x00   ; /
        .byte   0x38, 0x44, 0x4C, 0x54, 0x64, 0x44, 0x38, 0x00   ; 0
        .byte   0x10, 0x30, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00   ; 1
        .byte   0x38, 0x44, 0x04, 0x08, 0x10, 0x20, 0x7C, 0x00   ; 2
        .byte   0x7C, 0x08, 0x10, 0x08, 0x04, 0x44, 0x38, 0x00   ; 3
        .byte   0x08, 0x18, 0x28, 0x48, 0x7C, 0x08, 0x08, 0x00   ; 4
        .byte   0x7C, 0x40, 0x78, 0x04, 0x04, 0x44, 0x38, 0x00   ; 5
        .byte   0x18, 0x20, 0x40, 0x78, 0x44, 0x44, 0x38, 0x00   ; 6
        .byte   0x7C, 0x04, 0x08, 0x10, 0x20, 0x20, 0x20, 0x00   ; 7
        .byte   0x38, 0x44, 0x44, 0x38, 0x44, 0x44, 0x38, 0x00   ; 8
        .byte   0x38, 0x44, 0x44, 0x3C, 0x04, 0x08, 0x30, 0x00   ; 9
        .byte   0x00, 0x30, 0x30, 0x00, 0x30, 0x30, 0x00, 0x00   ; :
        .byte   0x00, 0x30, 0x30, 0x00, 0x30, 0x10, 0x20, 0x00   ; semicolon
        .byte   0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0x00   ; <
        .byte   0x00, 0x00, 0x7C, 0x00, 0x7C, 0x00, 0x00, 0x00   ; =
        .byte   0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0x00   ; >
        .byte   0x38, 0x44, 0x04, 0x08, 0x10, 0x00, 0x10, 0x00   ; ?
        .byte   0x38, 0x44, 0x5C, 0x54, 0x5C, 0x40, 0x38, 0x00   ; @
        .byte   0x38, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x44, 0x00   ; A
        .byte   0x78, 0x44, 0x44, 0x78, 0x44, 0x44, 0x78, 0x00   ; B
        .byte   0x38, 0x44, 0x40, 0x40, 0x40, 0x44, 0x38, 0x00   ; C
        .byte   0x78, 0x44, 0x44, 0x44, 0x44, 0x44, 0x78, 0x00   ; D
        .byte   0x7C, 0x40, 0x40, 0x78, 0x40, 0x40, 0x7C, 0x00   ; E
        .byte   0x7C, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x00   ; F
        .byte   0x38, 0x44, 0x40, 0x5C, 0x44, 0x44, 0x3C, 0x00   ; G
        .byte   0x44, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x44, 0x00   ; H
        .byte   0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00   ; I
        .byte   0x1C, 0x08, 0x08, 0x08, 0x08, 0x48, 0x30, 0x00   ; J
        .byte   0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44, 0x00   ; K
        .byte   0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7C, 0x00   ; L
        .byte   0x44, 0x6C, 0x54, 0x54, 0x44, 0x44, 0x44, 0x00   ; M
        .byte   0x44, 0x44, 0x64, 0x54, 0x4C, 0x44, 0x44, 0x00   ; N
        .byte   0x38, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0x00   ; O
        .byte   0x78, 0x44, 0x44, 0x78, 0x40, 0x40, 0x40, 0x00   ; P
        .byte   0x38, 0x44, 0x44, 0x44, 0x54, 0x48, 0x34, 0x00   ; Q
        .byte   0x78, 0x44, 0x44, 0x78, 0x50, 0x48, 0x44, 0x00   ; R
        .byte   0x3C, 0x40, 0x40, 0x38, 0x04, 0x04, 0x78, 0x00   ; S
        .byte   0x7C, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00   ; T
        .byte   0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0x00   ; U
        .byte   0x44, 0x44, 0x44, 0x44, 0x44, 0x28, 0x10, 0x00   ; V
        .byte   0x44, 0x44, 0x44, 0x54, 0x54, 0x54, 0x28, 0x00   ; W
        .byte   0x44, 0x44, 0x28, 0x10, 0x28, 0x44, 0x44, 0x00   ; X
        .byte   0x44, 0x44, 0x28, 0x10, 0x10, 0x10, 0x10, 0x00   ; Y
        .byte   0x7C, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7C, 0x00   ; Z
        .byte   0x38, 0x20, 0x20, 0x20, 0x20, 0x20, 0x38, 0x00   ; [
        .byte   0x00, 0x40, 0x20, 0x10, 0x08, 0x04, 0x00, 0x00   ; backslash
        .byte   0x38, 0x08, 0x08, 0x08, 0x08, 0x08, 0x38, 0x00   ; ]
        .byte   0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00   ; ^
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7C   ; _
        .byte   0x20, 0x10, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00   ; `
        .byte   0x00, 0x00, 0x38, 0x04, 0x3C, 0x44, 0x3C, 0x00   ; a
        .byte   0x40, 0x40, 0x58, 0x64, 0x44, 0x44, 0x78, 0x00   ; b
        .byte   0x00, 0x00, 0x38, 0x40, 0x40, 0x44, 0x38, 0x00   ; c
        .byte   0x04, 0x04, 0x34, 0x4C, 0x44, 0x44, 0x3C, 0x00   ; d
        .byte   0x00, 0x00, 0x38, 0x44, 0x7C, 0x40, 0x38, 0x00   ; e
        .byte   0x18, 0x24, 0x20, 0x70, 0x20, 0x20, 0x20, 0x00   ; f
        .byte   0x00, 0x00, 0x3C, 0x44, 0x44, 0x3C, 0x04, 0x38   ; g
        .byte   0x40, 0x40, 0x58, 0x64, 0x44, 0x44, 0x44, 0x00   ; h
        .byte   0x10, 0x00, 0x30, 0x10, 0x10, 0x10, 0x38, 0x00   ; i
        .byte   0x08, 0x00, 0x18, 0x08, 0x08, 0x08, 0x48, 0x30   ; j
        .byte   0x40, 0x40, 0x48, 0x50, 0x60, 0x50, 0x48, 0x00   ; k
        .byte   0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00   ; l
        .byte   0x00, 0x00, 0x68, 0x54, 0x54, 0x54, 0x44, 0x00   ; m
        .byte   0x00, 0x00, 0x58, 0x64, 0x44, 0x44, 0x44, 0x00   ; n
        .byte   0x00, 0x00, 0x38, 0x44, 0x44, 0x44, 0x38, 0x00   ; o
        .byte   0x00, 0x00, 0x78, 0x44, 0x44, 0x78, 0x40, 0x40   ; p
        .byte   0x00, 0x00, 0x3C, 0x44, 0x44, 0x3C, 0x04, 0x04   ; q
        .byte   0x00, 0x00, 0x58, 0x64, 0x40, 0x40, 0x40, 0x00   ; r
        .byte   0x00, 0x00, 0x3C, 0x40, 0x38, 0x04, 0x78, 0x00   ; s
        .byte   0x20, 0x20, 0x70, 0x20, 0x20, 0x24, 0x18, 0x00   ; t
        .byte   0x00, 0x00, 0x44, 0x44, 0x44, 0x4C, 0x34, 0x00   ; u
        .byte   0x00, 0x00, 0x44, 0x44, 0x44, 0x28, 0x10, 0x00   ; v
        .byte   0x00, 0x00, 0x44, 0x44, 0x54, 0x54, 0x28, 0x00   ; w
        .byte   0x00, 0x00, 0x44, 0x28, 0x10, 0x28, 0x44, 0x00   ; x
        .byte   0x00, 0x00, 0x44, 0x44, 0x44, 0x3C, 0x04, 0x38   ; y
        .byte   0x00, 0x00, 0x7C, 0x08, 0x10, 0x20, 0x7C, 0x00   ; z
        .byte   0x0C, 0x10, 0x10, 0x20, 0x10, 0x10, 0x0C, 0x00   ; {
        .byte   0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00   ; |
        .byte   0x60, 0x10, 0x10, 0x08, 0x10, 0x10, 0x60, 0x00   ; }
        .byte   0x00, 0x00, 0x20, 0x54, 0x08, 0x00, 0x00, 0x00   ; ~

pbuf:     .zero 128
inp:      .zero IN_MAX + 1
msg:      .zero IN_MAX + 8
next_msg: .zero IN_MAX + 8
