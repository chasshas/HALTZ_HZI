; SCOPE: the I/O module's inputs drawn as an oscilloscope. Three traces run from right to
; left, two pixels a frame: the stick's x (cyan) and y (yellow) and the knob (magenta), with
; their values. A typed key draws a white line across all three and shows its character and
; HID usage code; the stick button marks the y trace red.
; Turn the I/O module's speed knob down and the traces become stairs: the I/O board then
; samples its inputs only every 10 to 500 ms, and the CPU sees each value until the next.
; The picture scrolls with BMP_COPY (the GPU moves it; nothing is redrawn by the CPU).
; Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/scope.s
;   build-sim/hzsim tools/vm-examples/scope.hzp

        .title  "SCOPE"

LAYERS_BMP_TEXT = 0x09
TOP        = 20             ; the traces' area: y 20..229
HEIGHT     = 210
STEP       = 2              ; pixels a frame
NEW_X      = 320 - STEP     ; the new columns
X_MID      = 56             ; band centres
Y_MID      = 128
K_BASE     = 222            ; the knob band: 222 (0) up to 166 (255)
C_X        = 6              ; cyan
C_Y        = 5              ; yellow
C_K        = 7              ; magenta
C_AXIS     = 8              ; dark grey
C_KEY      = 1              ; white
C_BUTTON   = 2              ; red
KEY_ESCAPE = 0x29
QUOTE      = 39

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        movi    r0, 0x0006
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 3
        sys     LOCATE
        movi    r0, x_label
        sys     PRINT
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 13
        sys     LOCATE
        movi    r0, y_label
        sys     PRINT
        movi    r0, 0x0007
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 20
        sys     LOCATE
        movi    r0, k_label
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 29
        sys     LOCATE
        movi    r0, key_label
        sys     PRINT
        call    hide
        movi8   r0, X_MID
        sta     r0, [px]
        movi8   r0, Y_MID
        sta     r0, [py]
        movi8   r0, K_BASE
        sta     r0, [pk]

frame:  movi8   r0, STEP        ; everything moves left
        movi8   r1, TOP
        movi    r2, 320 - STEP
        movi8   r3, HEIGHT
        push    r4, r5
        movi8   r4, 0
        movi8   r5, TOP
        sys     BMP_COPY
        movi    r0, NEW_X       ; the new columns: empty
        movi8   r1, TOP
        movi8   r2, STEP
        movi8   r3, HEIGHT
        movi8   r4, 0
        sys     BMP_FILL
        pop     r4, r5
        lda     r0, [tick]      ; a dotted axis in each band
        inc     r0
        sta     r0, [tick]
        andi    r0, 3
        bne     no_axis
        movi8   r0, X_MID
        call    dot
        movi8   r0, Y_MID
        call    dot
        movi8   r0, K_BASE
        call    dot
no_axis:
        call    keys

        sys     STICK           ; r0 x, r1 y, r2 buttons
        push    r1, r2
        push    r0
        movi8   r1, 4           ; the value at column 4 of row 3
        movi8   r2, 3
        call    value
        pop     r0
        call    to_y            ; x: y = X_MID - x * 3 / 100
        addi    r0, X_MID
        movi    r1, px
        movi8   r2, C_X
        call    trace
        pop     r1, r2
        push    r2
        mov     r0, r1
        push    r0
        movi8   r1, 4
        movi8   r2, 13
        call    value
        pop     r0
        call    to_y
        addi    r0, Y_MID
        movi    r1, py
        movi8   r2, C_Y
        call    trace
        pop     r2
        andi    r2, 1           ; the stick button: a red mark under the y trace
        beq     knob
        push    r4
        movi    r0, NEW_X
        movi8   r1, Y_MID + 34
        movi8   r2, STEP
        movi8   r3, 4
        movi8   r4, C_BUTTON
        sys     BMP_FILL
        pop     r4

knob:   sys     KNOB            ; 0..255: y = K_BASE - knob * 7 / 32 (56 pixels)
        push    r0
        movi8   r1, 4
        movi8   r2, 20
        call    value
        pop     r0
        movi8   r1, 7
        mul     r0, r1
        shrq    r0, 5
        neg     r0
        addi    r0, K_BASE
        movi    r1, pk
        movi8   r2, C_K
        call    trace
        sys     FRAME
        jmp     frame

; keys: each key draws a white line over the new column and shows itself.
keys:   push    r4, r5
k_next: sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     k_out
        cmpi8   r1, KEY_ESCAPE
        bne     k_mark
        movi8   r0, 0
        sys     EXIT
k_mark: mov     r4, r0
        mov     r5, r1
        push    r4
        movi    r0, NEW_X
        movi8   r1, TOP
        movi8   r2, 1
        movi8   r3, HEIGHT
        movi8   r4, C_KEY
        sys     BMP_FILL
        pop     r4
        movi8   r0, 12          ; "key: 'a'  usage 0x0004"
        movi8   r1, 29
        sys     LOCATE
        movi    r0, 0x0001
        sys     COLOR
        cmpq    r4, 0           ; no character (arrows, F keys): '-'
        bne     k_char
        movi8   r4, '-'
k_char: movi8   r0, QUOTE
        sys     PUTC
        mov     r0, r4
        sys     PUTC
        movi8   r0, QUOTE
        sys     PUTC
        movi    r0, usage_text
        sys     PRINT
        mov     r0, r5
        movi8   r1, 2           ; hex
        sys     PRINT_NUM
        call    hide
        movi8   r0, 2           ; a click
        movi8   r1, 1
        sys     SFX
        bra     k_next
k_out:  pop     r4, r5
        ret

; to_y: r0 = -r0 * 3 / 100 (stick -1000..1000 to -30..30 pixels, up = up).
to_y:   movi8   r1, 3
        mul     r0, r1
        movi8   r1, 100
        divs    r0, r1
        neg     r0
        ret

; trace: a line from the last point (word at r1) to (319, r0) in colour r2.
trace:  push    r4, r5
        mov     r5, r1
        mov     r4, r2
        mov     r3, r0
        ld      r1, [r5]
        st      r3, [r5]
        movi    r0, NEW_X - 1
        movi    r2, 319
        sys     BMP_LINE        ; x0, y0, x1, y1, colour
        pop     r4, r5
        ret

; dot: an axis dot at the right edge, y = r0.
dot:    push    r4
        mov     r1, r0
        movi    r0, 319
        movi8   r2, 1
        movi8   r3, 1
        movi8   r4, C_AXIS
        sys     BMP_FILL
        pop     r4
        ret

; value: signed r0 at column r1, row r2, in 6 characters.
value:  push    r0
        mov     r0, r1
        mov     r1, r2
        sys     LOCATE
        movi    r0, 0x1009      ; light grey on black
        sys     COLOR
        pop     r0
        movi8   r1, 1
        sys     PRINT_NUM
        movi    r0, pad_text
        sys     PRINT
        call    hide
        ret

; hide: no text cursor. COLOR sends the console's text and cursor first; the console sends
; its cursor again only when it moves, so it stays hidden until the next print.
hide:   push    r0, r1, r2
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r0, r1, r2
        ret

px:         .word 0
py:         .word 0
pk:         .word 0
tick:       .word 0
title_text: .asciz " SCOPE  the I/O module's inputs\n Turn its speed knob down: stairs"
x_label:    .asciz "x"
y_label:    .asciz "y"
k_label:    .asciz "k"
key_label:  .asciz "last key:"
usage_text: .asciz "  usage 0x"
pad_text:   .asciz "  "
