; PLAY: the system calls together. The stick moves a ball (a sprite), the stick click plays
; a coin sound, typed keys appear and beep and change the LED colour, Esc quits.
; A jingle on voice A at the start. One SYS FRAME per frame.
;   build-host/hzrun -t -k "$(printf 'hi\033')" tools/vm-examples/play.hzp    (\033 = Esc)

        .title  "PLAY"

X_MAX       = 320 - 16
Y_MAX       = 240 - 16
SPR_VISIBLE = 0x80
LED_SOLID   = 0
SFX_KEY     = 2
SFX_OK      = 3
SFX_COIN    = 5
KEY_ESCAPE  = 0x29

start:  sys     GFX_INIT
        movi    r0, intro
        sys     PRINT
        movi8   r0, 1           ; pattern 1 = the ball
        movi    r1, ball
        sys     PATTERN_LOAD
        movi8   r0, 0           ; voice A
        movi8   r1, 1           ; REPLACE
        movi8   r2, 60          ; ms per tick
        movi    r3, jingle
        movi8   r4, 4           ; notes
        sys     NOTES
        movi8   r0, LED_SOLID   ; green
        movi8   r1, 0
        movi8   r2, 255
        movi8   r3, 0
        movi8   r4, 0
        movi8   r5, 0
        sys     LED

frame:  sys     STICK           ; r0 x, r1 y (-1000..1000, up = +), r2 buttons
        mov     r6, r2
        movi    r3, 200
        divs    r0, r3          ; -5..5 pixels per frame
        divs    r1, r3
        lda     r4, [px]
        add     r4, r0
        cmpi    r4, 0
        bge     x_lo_ok
        movi8   r4, 0
x_lo_ok: cmpi   r4, X_MAX
        ble     x_hi_ok
        movi    r4, X_MAX
x_hi_ok: sta    r4, [px]
        lda     r5, [py]
        sub     r5, r1          ; the screen's y goes down
        cmpi    r5, 0
        bge     y_lo_ok
        movi8   r5, 0
y_lo_ok: cmpi   r5, Y_MAX
        ble     y_hi_ok
        movi8   r5, Y_MAX
y_hi_ok: sta    r5, [py]
        movi8   r0, 0           ; sprite 0
        mov     r1, r4
        mov     r2, r5
        movi8   r3, 1
        movi8   r4, SPR_VISIBLE
        sys     SPRITE_SET

        lda     r0, [old_buttons] ; stick click just pressed: coin
        sta     r6, [old_buttons]
        not     r0
        and     r0, r6
        andi    r0, 1
        beq     keys
        movi8   r0, SFX_COIN
        movi8   r1, 1           ; voice B
        sys     SFX

keys:   sys     KEY_GET         ; r0 char, r1 usage (0 = none), r2 modifiers
        cmpq    r1, 0
        beq     show
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        cmpq    r0, 0
        beq     keys            ; a key without a character (arrows, F keys)
        sys     PUTC
        movi8   r0, SFX_KEY
        movi8   r1, 1
        sys     SFX
        lda     r0, [hue]       ; next LED colour
        inc     r0
        cmpq    r0, 6
        bcs     hue_ok
        movi8   r0, 0
hue_ok: sta     r0, [hue]
        mov     r3, r0
        shlq    r3, 1
        add     r3, r0          ; r3 = hue x 3
        addi    r3, colours
        ldb     r1, [r3]
        ldb     r2, [r3+1]
        ldb     r3, [r3+2]
        movi8   r0, LED_SOLID
        movi8   r4, 0
        movi8   r5, 0
        sys     LED
        bra     keys

show:   sys     FRAME
        jmp     frame

quit:   movi    r0, bye
        sys     PRINT
        movi8   r0, SFX_OK
        movi8   r1, 0
        sys     SFX
        movi8   r0, 0
        sys     EXIT

px:          .word 152
py:          .word 112
old_buttons: .word 0
hue:         .word 0
colours:     .byte 0, 255, 0,   255, 0, 0,   255, 160, 0
             .byte 255, 255, 0, 0, 0, 255,   255, 0, 255
jingle:      .byte 72, 2, 76, 2, 79, 2, 84, 4     ; C5 E5 G5 C6
intro:       .asciz "PLAY\n\nstick  move the ball\nclick  coin\nkeys   type, beep, LED colour\nEsc    quit\n\n"
bye:         .asciz "\nBYE\n"

; 16 x 16, 4 bits a pixel, bank 0: 5 yellow, A orange, 1 white
ball:
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
        .byte   0x00, 0x00, 0xAA, 0xAA, 0xAA, 0xAA, 0x00, 0x00   ; ....AAAAAAAA....
        .byte   0x00, 0x0A, 0xAA, 0x55, 0x55, 0xAA, 0xA0, 0x00   ; ...AAA5555AAA...
        .byte   0x00, 0xAA, 0x55, 0x55, 0x55, 0x55, 0xAA, 0x00   ; ..AA55555555AA..
        .byte   0x0A, 0xA5, 0x11, 0x15, 0x55, 0x55, 0x5A, 0xA0   ; .AA5111555555AA.
        .byte   0x0A, 0xA5, 0x11, 0x15, 0x55, 0x55, 0x5A, 0xA0   ; .AA5111555555AA.
        .byte   0x0A, 0x55, 0x11, 0x15, 0x55, 0x55, 0x55, 0xA0   ; .A551115555555A.
        .byte   0x0A, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xA0   ; .A555555555555A.
        .byte   0x0A, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xA0   ; .A555555555555A.
        .byte   0x0A, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0xA0   ; .A555555555555A.
        .byte   0x0A, 0xA5, 0x55, 0x55, 0x55, 0x55, 0x5A, 0xA0   ; .AA5555555555AA.
        .byte   0x0A, 0xA5, 0x55, 0x55, 0x55, 0x55, 0x5A, 0xA0   ; .AA5555555555AA.
        .byte   0x00, 0xAA, 0x55, 0x55, 0x55, 0x55, 0xAA, 0x00   ; ..AA55555555AA..
        .byte   0x00, 0x0A, 0xAA, 0x55, 0x55, 0xAA, 0xA0, 0x00   ; ...AAA5555AAA...
        .byte   0x00, 0x00, 0xAA, 0xAA, 0xAA, 0xAA, 0x00, 0x00   ; ....AAAAAAAA....
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
