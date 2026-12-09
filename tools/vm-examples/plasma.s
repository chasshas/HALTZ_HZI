; PLASMA: the demo-scene plasma, drawn once and moved by the palette alone. The CPU works out a
; colour number for each of 160 x 120 points from four sine waves (a table of 256 sines made
; with SINCOS at the start), two rows a frame. After that every frame sends just one PALETTE
; call (128 colours, two messages): the GPU recolours the whole screen, the picture flows.
; A new pattern and colour scheme every 15 s (or Space). The knob sets the speed. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/plasma.s
;   build-sim/hzsim tools/vm-examples/plasma.hzp

        .title  "PLASMA"

FIRST      = 64             ; palette entries 64-191 are the plasma's
NCOL       = 128
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C
NEW_AFTER  = 900            ; frames (15 s)

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r4, 0           ; sines: s[i] = 128 + 127 sin(i / 256 turn)
sn_l:   mov     r0, r4
        shlq    r0, 8
        sys     SINCOS
        sarq    r0, 7
        addi    r0, 127
        mov     r1, r4
        addi    r1, sines
        stb     r0, [r1]
        inc     r4
        cmpi    r4, 256
        bcs     sn_l
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi8   r0, 0
        sta     r0, [variant]

new:    call    scheme          ; the colours of this variant
        call    caption
        movi8   r0, 0
        sta     r0, [row]
        movi    r0, NEW_AFTER
        sta     r0, [timer]

frame:  call    keys
        lda     r0, [row]       ; still drawing: two rows a frame
        cmpi8   r0, 120
        bcc     fr_pal
        call    draw_row
        call    draw_row
fr_pal: sys     KNOB            ; the colours move by 1 + knob / 32 a frame
        shrq    r0, 5
        inc     r0
        lda     r1, [phase]
        add     r1, r0
        andi    r1, NCOL - 1
        sta     r1, [phase]
        movi8   r0, FIRST       ; PALETTE 64, window at phase, 128 colours
        shlq    r1, 1
        addi    r1, ramp
        movi8   r2, NCOL
        sys     PALETTE
        sys     FRAME
        lda     r0, [timer]
        dec     r0
        sta     r0, [timer]
        bne     frame
        lda     r0, [variant]   ; the next pattern
        inc     r0
        andi    r0, 3
        sta     r0, [variant]
        jmp     new

; draw_row: the plasma's row [row] (160 points, each 2 x 2 pixels).
draw_row:
        push    r4, r5, r6, r7
        lda     r0, [variant]   ; this variant's four multipliers
        shlq    r0, 3
        addi    r0, params
        ld      r4, [r0]        ; kx
        ld      r5, [r0+2]      ; ky
        ld      r6, [r0+4]      ; kd
        ld      r7, [r0+6]      ; ks
        sta     r4, [kx]
        sta     r6, [kd]
        sta     r7, [ks]
        lda     r0, [row]       ; the row's own part: s[y ky]
        mul     r0, r5
        andi    r0, 255
        addi    r0, sines
        ldb     r0, [r0]
        sta     r0, [rowpart]
        movi    r6, line
        movi8   r7, 0           ; x
dr_px:  mov     r0, r7          ; s[x kx]
        lda     r1, [kx]
        mul     r0, r1
        andi    r0, 255
        addi    r0, sines
        ldb     r4, [r0]
        lda     r0, [rowpart]
        add     r4, r0
        mov     r0, r7          ; s[(x + y) kd]
        lda     r1, [row]
        add     r0, r1
        lda     r1, [kd]
        mul     r0, r1
        andi    r0, 255
        addi    r0, sines
        ldb     r0, [r0]
        add     r4, r0
        mov     r0, r7          ; s[s[x 2] + y ks]: swirls
        shlq    r0, 1
        andi    r0, 255
        addi    r0, sines
        ldb     r0, [r0]
        lda     r1, [row]
        lda     r2, [ks]
        mul     r1, r2
        add     r0, r1
        andi    r0, 255
        addi    r0, sines
        ldb     r0, [r0]
        add     r4, r0
        shrq    r4, 1           ; colour = 64 + (sum / 2) mod 128
        andi    r4, NCOL - 1
        addi    r4, FIRST
        mov     r0, r4          ; two pixels
        shlq    r0, 8
        or      r0, r4
        st      r0, [r6]
        addq    r6, 2
        inc     r7
        cmpi8   r7, 160
        bcs     dr_px
        lda     r5, [row]       ; the row on the screen, twice
        shlq    r5, 1
        movi8   r0, 0
        mov     r1, r5
        movi    r2, line
        movi    r3, 320
        sys     BMP_PIXELS
        movi8   r0, 0
        mov     r1, r5
        movi    r2, 320
        movi8   r3, 1
        movi8   r4, 0
        inc     r5
        sys     BMP_COPY
        lda     r0, [row]
        inc     r0
        sta     r0, [row]
        pop     r4, r5, r6, r7
        ret

; scheme: the 128-colour ramp for this variant, from its 8 key colours (16 steps between
; each two, round to the first), written twice so any 128 in a row can be sent at once.
scheme: push    r4, r5, r6, r7
        lda     r4, [variant]   ; key colours: 8 x (r, g, b)
        movi8   r0, 24
        mul     r4, r0
        addi    r4, keys_rgb
        movi    r5, ramp
        movi8   r6, 0           ; key
sc_key: mov     r7, r6          ; the next key (round)
        inc     r7
        andi    r7, 7
        movi8   r0, 3
        mul     r7, r0
        lda     r0, [variant]
        movi8   r1, 24
        mul     r0, r1
        add     r7, r0
        addi    r7, keys_rgb
        movi8   r3, 0           ; step 0-15
sc_st:  push    r3
        movi8   r0, 0           ; red: a + (b - a) x step / 16, 5 bits
        call    lerp
        shrq    r0, 3
        shlq    r0, 11
        mov     r2, r0
        pop     r3
        push    r3
        movi8   r0, 1           ; green, 6 bits
        call    lerp
        shrq    r0, 2
        shlq    r0, 5
        or      r2, r0
        pop     r3
        push    r3
        movi8   r0, 2           ; blue, 5 bits
        call    lerp
        shrq    r0, 3
        or      r2, r0
        pop     r3
        st      r2, [r5]
        addq    r5, 2
        inc     r3
        cmpi8   r3, 16
        bcs     sc_st
        addq    r4, 3
        inc     r6
        cmpq    r6, 7
        bls     sc_key
        movi    r4, ramp        ; the second copy
        movi    r5, ramp + NCOL * 2
        movi8   r6, NCOL
sc_cp:  ld      r0, [r4]
        st      r0, [r5]
        addq    r4, 2
        addq    r5, 2
        dbnz    r6, sc_cp
        pop     r4, r5, r6, r7
        ret

; lerp: r0 = channel r0 of key r4 to key r7 at step r3 (of 16). Keeps r2-r7.
lerp:   push    r2
        mov     r1, r0
        add     r1, r4
        ldb     r2, [r1]        ; a
        mov     r1, r0
        add     r1, r7
        ldb     r1, [r1]        ; b
        sub     r1, r2
        mul     r1, r3
        sarq    r1, 4
        mov     r0, r2
        add     r0, r1
        pop     r2
        ret

; caption: the name of the scheme for a moment (row 29).
caption:
        movi    r0, 0x1001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        movi    r0, t_cap
        sys     PRINT
        lda     r0, [variant]
        shlq    r0, 3
        addi    r0, t_names
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

; keys: Space: the next pattern now; Esc quits.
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
        sta     r0, [timer]
        bra     keys
ky_out: ret

variant:    .word 0
row:        .word 0
timer:      .word 0
phase:      .word 0
kx:         .word 0
kd:         .word 0
ks:         .word 0
rowpart:    .word 0
; per variant: kx, ky, kd, ks
params:     .word 3, 2, 1, 4
            .word 5, 3, 2, 2
            .word 2, 5, 3, 6
            .word 7, 7, 1, 3
; per variant: 8 key colours (r, g, b)
keys_rgb:   .byte 255, 0, 0,  255, 160, 0,  255, 255, 0,  0, 220, 0
            .byte 0, 200, 255,  0, 40, 255,  160, 0, 255,  255, 0, 160
            .byte 0, 0, 0,  120, 0, 0,  255, 40, 0,  255, 160, 0
            .byte 255, 255, 120,  255, 160, 0,  255, 40, 0,  120, 0, 0
            .byte 0, 0, 40,  0, 40, 120,  0, 140, 200,  120, 240, 255
            .byte 255, 255, 255,  120, 240, 255,  0, 140, 200,  0, 40, 120
            .byte 20, 0, 40,  120, 0, 160,  255, 60, 200,  255, 200, 240
            .byte 60, 255, 200,  0, 160, 120,  0, 60, 80,  40, 0, 80
t_cap:      .asciz " PLASMA  1 PALETTE call a frame:  "
t_names:    .asciz "rainbow"
            .asciz "fire   "
            .asciz "ice    "
            .asciz "neon   "
sines:      .zero 256
line:       .zero 320
ramp:       .zero NCOL * 4
