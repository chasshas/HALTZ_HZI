; SPIRO: a spirograph. A small wheel (radius r) rolls inside a ring (radius R) and a pen at
; distance d from the wheel's centre draws (a hypotrochoid):
;   x = (R - r) cos a + d cos b,  y = (R - r) sin a - d sin b,  b = a (R - r) / r
; Two SINCOS calls and a BMP_LINE a step; b is kept exactly as a fraction, so the curve closes
; where it began. A new wheel, pen and colours when it is done. The knob: steps a frame.
; Space: the next one now. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/spiro.s
;   build-sim/hzsim tools/vm-examples/spiro.hzp

        .title  "SPIRO"

STEP_A     = 128            ; a moves 128 / 65536 of a turn a step (512 steps a turn)
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
new:    movi8   r0, 0           ; a clean page
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        push    r4
        movi8   r4, 16
        sys     BMP_FILL
        pop     r4
        call    choose
        call    caption
        movi8   r0, 0
        sta     r0, [a]
        sta     r0, [b]
        sta     r0, [brem]
        sta     r0, [count]
        sta     r0, [count + 2]
        call    point
        sta     r0, [px]
        sta     r1, [py]

frame:  call    keys
        lda     r0, [skip]
        cmpq    r0, 0
        bne     done
        sys     KNOB            ; 1 + knob / 16 steps a frame
        shrq    r0, 4
        inc     r0
        mov     r4, r0
fr_st:  call    advance
        call    point
        push    r4
        push    r0, r1          ; a line from the last point
        mov     r2, r0
        mov     r3, r1
        lda     r0, [px]
        lda     r1, [py]
        call    colour
        mov     r4, r0
        lda     r0, [px]
        lda     r1, [py]
        sys     BMP_LINE
        pop     r0, r1
        sta     r0, [px]
        sta     r1, [py]
        pop     r4
        lda     r0, [count]     ; closed?
        inc     r0
        sta     r0, [count]
        lda     r1, [steps]
        cmp     r0, r1
        bcc     done
        dbnz    r4, fr_st
        sys     FRAME
        jmp     frame
done:   movi8   r0, 0
        sta     r0, [skip]
        movi8   r0, 3           ; a beep, a pause
        movi8   r1, 0
        sys     SFX
        movi8   r4, 120
dn_w:   sys     FRAME
        call    keys
        lda     r0, [skip]
        cmpq    r0, 0
        bne     dn_go
        dbnz    r4, dn_w
dn_go:  movi8   r0, 0
        sta     r0, [skip]
        jmp     new

; choose: a random ring, wheel and pen that fit the screen; how many steps until it closes.
choose: sys     RANDOM          ; R 70-109
        andi    r0, 31
        addi    r0, 70
        sta     r0, [bigr]
        sys     RANDOM          ; r 12 .. R - 12
        lda     r1, [bigr]
        addi    r1, -24
        modu    r0, r1
        addi    r0, 12
        sta     r0, [smallr]
        lda     r1, [bigr]      ; d up to 110 - (R - r), at least 8
        sub     r1, r0
        sta     r1, [rr]
        neg     r1
        addi    r1, 110
        cmpi8   r1, 9
        bge     ch_d
        movi8   r1, 9
ch_d:   mov     r2, r1          ; from a third of it up
        movi8   r3, 3
        divu    r2, r3
        sub     r1, r2
        sys     RANDOM
        modu    r0, r1
        add     r0, r2
        cmpi8   r0, 8
        bge     ch_d2
        movi8   r0, 8
ch_d2:  sta     r0, [pen]
        lda     r0, [rr]        ; b's step = STEP_A x (R - r) / r = bq + brm / r
        movi8   r1, STEP_A
        mul     r0, r1
        lda     r1, [smallr]
        mov     r2, r0
        divu    r0, r1
        sta     r0, [bq]
        modu    r2, r1
        sta     r2, [brm]
        lda     r0, [bigr]      ; steps until it closes: 512 x r / gcd(R, r)
        lda     r1, [smallr]
gcd:    cmpq    r1, 0
        beq     gcd_done
        mov     r2, r0
        modu    r2, r1
        mov     r0, r1
        mov     r1, r2
        bra     gcd
gcd_done:
        lda     r1, [smallr]
        divu    r1, r0          ; turns of a
        movi    r0, 65535 // STEP_A
        inc     r0
        mul     r0, r1
        bcc     ch_s
        movi    r0, 0xFFFF
ch_s:   sta     r0, [steps]
        sys     RANDOM          ; colours: a start and a speed in the colour cube
        andi    r0, 0xFF
        sta     r0, [hue]
        ret

; advance: one step of a, and b by the exact fraction.
advance:
        lda     r0, [a]
        addi    r0, STEP_A
        sta     r0, [a]
        lda     r0, [b]
        lda     r1, [bq]
        add     r0, r1
        lda     r1, [brem]
        lda     r2, [brm]
        add     r1, r2
        lda     r2, [smallr]
        cmp     r1, r2
        bcs     ad_ok
        sub     r1, r2
        inc     r0
ad_ok:  sta     r1, [brem]
        sta     r0, [b]
        ret

; point: r0, r1 = the pen on the screen now.
point:  push    r4, r5
        lda     r0, [a]
        sys     SINCOS          ; r0 sin a, r1 cos a
        sarq    r0, 7
        sarq    r1, 7
        lda     r2, [rr]
        mul     r0, r2
        mul     r1, r2
        mov     r4, r1          ; x part
        mov     r5, r0          ; y part
        lda     r0, [b]
        sys     SINCOS
        sarq    r0, 7
        sarq    r1, 7
        lda     r2, [pen]
        mul     r0, r2
        mul     r1, r2
        add     r4, r1
        sub     r5, r0
        sarq    r4, 7
        sarq    r5, 7
        mov     r0, r4
        addi    r0, 160
        mov     r1, r5
        addi    r1, 120
        pop     r4, r5
        ret

; colour: r0 = a colour of the cube that changes slowly along the curve.
colour: lda     r0, [count]
        shrq    r0, 5
        lda     r1, [hue]
        add     r0, r1
        andi    r0, 15
        addi    r0, rainbow
        ldb     r0, [r0]
        ret

; caption: the numbers of this curve on the bottom row.
caption:
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 29
        sys     LOCATE
        movi    r0, t_r
        sys     PRINT
        lda     r0, [bigr]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_w
        sys     PRINT
        lda     r0, [smallr]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_d
        sys     PRINT
        lda     r0, [pen]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_s
        sys     PRINT
        lda     r0, [steps]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

; keys: Space: the next curve; Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     ky_out
        cmpi8   r1, KEY_ESCAPE
        bne     ky_sp
        movi8   r0, 0
        sys     EXIT
ky_sp:  cmpi8   r1, KEY_SPACE
        bne     keys
        movi8   r0, 1
        sta     r0, [skip]
        bra     keys
ky_out: ret

a:          .word 0
b:          .word 0
bq:         .word 0
brm:        .word 0
brem:       .word 0
bigr:       .word 0
smallr:     .word 0
rr:         .word 0
pen:        .word 0
steps:      .word 0
count:      .word 0, 0
px:         .word 0
py:         .word 0
hue:        .word 0
skip:       .word 0
; 16 bright colours of the cube, round the colour wheel
rainbow:    .byte 196, 202, 208, 214, 220, 190, 154, 118, 82, 48, 51, 45, 39, 33, 93, 201
t_r:        .asciz "SPIRO ring "
t_w:        .asciz " wheel "
t_d:        .asciz " pen "
t_s:        .asciz " steps "
