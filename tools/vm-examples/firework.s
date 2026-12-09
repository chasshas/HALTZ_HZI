; FIREWORK: rockets go up, burst into 32 sparks each, and the sparks fall and fade. Up to
; 160 sparks at once, each with its own position and speed (fixed point, 10.6), pulled down a
; little every frame and slowed by the air; each is a 2 x 2 dot drawn where it is now and drawn
; out where it was (two BMP_FILLs). The sparks go darker in four steps as they burn out. A
; bang on the I/O board for every burst, a whistle for every rocket. Space: a rocket now. The
; knob: how often. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/firework.s
;   build-sim/hzsim tools/vm-examples/firework.hzp

        .title  "FIREWORK"

NSPARK     = 160
PREC       = 12             ; a spark: x, y, vx, vy (10.6), life, colour row, drawn x, y
P_X        = 0
P_Y        = 2
P_VX       = 4
P_VY       = 6
P_LIFE     = 8              ; frames left (0: free)
P_HUE      = 9
P_DX       = 10             ; where it is drawn (pixels; 0xFF: nowhere)
P_DY       = 11
NROCKET    = 4
RREC       = 8              ; a rocket: x, y, vy (10.6), hue (0xFFFF: free)
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r0, 0           ; a night sky with a town
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 16
        sys     BMP_FILL
        call    town
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 0
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi    r4, rockets     ; all free
        movi8   r5, NROCKET
in_r:   movi    r0, 0xFFFF
        st      r0, [r4+6]
        addi    r4, RREC
        dbnz    r5, in_r
        movi    r4, sparks
        movi8   r5, NSPARK
in_s:   movi8   r0, 0
        stb     r0, [r4+P_LIFE]
        movi8   r0, 0xFF
        stb     r0, [r4+P_DX]
        addi    r4, PREC
        dbnz    r5, in_s

frame:  call    keys
        lda     r0, [timer]     ; a rocket every 20 + (255 - knob) / 3 frames
        dec     r0
        sta     r0, [timer]
        bgt     fr_go
        call    launch
        sys     KNOB
        neg     r0
        addi    r0, 255
        movi8   r1, 3
        divu    r0, r1
        addi    r0, 20
        sta     r0, [timer]
fr_go:  call    rockets_move
        call    sparks_move
        sys     FRAME
        jmp     frame

; launch: a free rocket from the ground, a random x and colour.
launch: push    r4, r5
        movi    r4, rockets
        movi8   r5, NROCKET
la_f:   ld      r0, [r4+6]
        cmpi    r0, 0xFFFF
        beq     la_go
        addi    r4, RREC
        dbnz    r5, la_f
        pop     r4, r5
        ret
la_go:  sys     RANDOM          ; x 40..279
        movi8   r1, 240
        modu    r0, r1
        addi    r0, 40
        shlq    r0, 6
        st      r0, [r4]
        movi    r0, 230 * 64
        st      r0, [r4+2]
        sys     RANDOM          ; up at 4 .. 5 pixels a frame (bursts 100-170 up)
        andi    r0, 63
        addi    r0, 256
        neg     r0
        st      r0, [r4+4]
        sys     RANDOM
        andi    r0, 7
        st      r0, [r4+6]
        movi8   r0, 6           ; a whistle (the "jump" sound)
        movi8   r1, 0
        sys     SFX
        pop     r4, r5
        ret

; rockets_move: up, slowing; a bright dot with a short trail; at the top they burst.
rockets_move:
        push    r4, r5, r6
        movi    r4, rockets
        movi8   r5, NROCKET
rm_l:   ld      r0, [r4+6]
        cmpi    r0, 0xFFFF
        beq     rm_n
        ld      r0, [r4]        ; the old dot: a dim trail
        sarq    r0, 6
        ld      r1, [r4+2]
        sarq    r1, 6
        movi8   r2, 1
        movi8   r3, 2
        push    r4
        movi8   r4, 94
        sys     BMP_FILL
        pop     r4
        ld      r0, [r4+4]      ; gravity
        addq    r0, 5
        st      r0, [r4+4]
        bpl     rm_burst
        ld      r1, [r4+2]
        add     r1, r0
        st      r1, [r4+2]
        ld      r0, [r4]        ; the new dot
        sarq    r0, 6
        sarq    r1, 6
        movi8   r2, 1
        movi8   r3, 2
        push    r4
        movi8   r4, 230
        sys     BMP_FILL
        pop     r4
        bra     rm_n
rm_burst:
        call    burst
        movi    r0, 0xFFFF
        st      r0, [r4+6]
rm_n:   addi    r4, RREC
        dbnz    r5, rm_l
        call    smoke
        pop     r4, r5, r6
        ret

; smoke: the rockets' trails fade: the column of each trail pixel is not tracked, so every
; frame a few random trail pixels in the sky are blacked out again.
smoke:  push    r4
        movi8   r4, 24
sm_l:   sys     RANDOM
        movi    r1, 320
        modu    r0, r1
        push    r0
        sys     RANDOM
        movi8   r1, 176
        modu    r0, r1
        addi    r0, 10
        mov     r1, r0
        pop     r0
        andi    r0, 0xFFFE
        movi8   r2, 2
        movi8   r3, 4
        push    r4
        movi8   r4, 16
        sys     BMP_FILL
        pop     r4
        dbnz    r4, sm_l
        pop     r4
        ret

; burst: 32 sparks from the rocket at r4, in a ring, colour row from its hue.
burst:  push    r4, r5, r6, r7
        movi8   r0, 12          ; a bang
        movi8   r1, 1
        sys     SFX
        movi    r6, sparks
        movi8   r7, 0           ; spark number in this burst
        sys     RANDOM          ; this burst's size: 2.5 .. 4 pixels a frame
        andi    r0, 95
        addi    r0, 160
        sta     r0, [bsize]
bu_f:   ldb     r0, [r6+P_LIFE] ; a free spark
        cmpq    r0, 0
        beq     bu_set
bu_nx:  addi    r6, PREC
        cmpi    r6, sparks + NSPARK * PREC
        bcs     bu_f
        bra     bu_out
bu_set: ld      r0, [r4]
        st      r0, [r6+P_X]
        ld      r0, [r4+2]
        st      r0, [r6+P_Y]
        mov     r0, r7          ; direction: 32 in a ring, a little random speed
        shlq    r0, 11
        sys     SINCOS          ; r0 sin, r1 cos (16384)
        push    r0
        sys     RANDOM
        andi    r0, 63
        lda     r2, [bsize]
        add     r2, r0
        pop     r0
        sarq    r0, 7           ; x speed = cos x size / 128 (10.6)
        sarq    r1, 7
        mul     r0, r2
        sarq    r0, 7
        mul     r1, r2
        sarq    r1, 7
        st      r1, [r6+P_VX]
        st      r0, [r6+P_VY]
        sys     RANDOM          ; life 45 .. 76 frames
        andi    r0, 31
        addi    r0, 45
        stb     r0, [r6+P_LIFE]
        ld      r0, [r4+6]
        stb     r0, [r6+P_HUE]
        inc     r7
        cmpi8   r7, 32
        bcs     bu_nx
bu_out: pop     r4, r5, r6, r7
        ret

; sparks_move: every spark: out where it was, gravity and air, in where it is.
sparks_move:
        push    r4, r5, r6, r7
        movi    r6, sparks
        movi8   r7, 0
sp_l:   ldb     r0, [r6+P_LIFE]
        cmpq    r0, 0
        bne     sp_live
        jmp     sp_n
sp_live:
        dec     r0
        stb     r0, [r6+P_LIFE]
        ldb     r0, [r6+P_DX]   ; out where it was
        cmpi8   r0, 0xFF
        beq     sp_mv
        shlq    r0, 1
        ldb     r1, [r6+P_DY]
        movi8   r2, 2
        movi8   r3, 2
        movi8   r4, 16
        sys     BMP_FILL
sp_mv:  ld      r0, [r6+P_VY]   ; gravity, air (speed x 31 / 32)
        addq    r0, 2
        mov     r1, r0
        sarq    r1, 5
        sub     r0, r1
        st      r0, [r6+P_VY]
        ld      r1, [r6+P_Y]
        add     r1, r0
        st      r1, [r6+P_Y]
        ld      r0, [r6+P_VX]
        mov     r1, r0
        sarq    r1, 5
        sub     r0, r1
        st      r0, [r6+P_VX]
        ld      r1, [r6+P_X]
        add     r1, r0
        st      r1, [r6+P_X]
        ldb     r0, [r6+P_LIFE] ; burnt out: gone
        cmpq    r0, 0
        beq     sp_gone
        ld      r0, [r6+P_X]    ; off the screen (or behind the town): gone
        sarq    r0, 6
        cmpi    r0, 318
        bcc     sp_gone
        ld      r1, [r6+P_Y]
        sarq    r1, 6
        cmpi8   r1, 10
        blt     sp_gone
        cmpi8   r1, 205
        bge     sp_gone
        shrq    r0, 1           ; drawn at even x: one byte holds it
        stb     r0, [r6+P_DX]
        stb     r1, [r6+P_DY]
        shlq    r0, 1
        ldb     r4, [r6+P_LIFE] ; colour: the hue's row, darker as life runs out
        shrq    r4, 4
        cmpq    r4, 3
        bls     sp_c
        movi8   r4, 3
sp_c:   neg     r4
        addq    r4, 3
        ldb     r2, [r6+P_HUE]
        shlq    r2, 2
        add     r4, r2
        addi    r4, fade
        ldb     r4, [r4]
        movi8   r2, 2
        movi8   r3, 2
        sys     BMP_FILL
        bra     sp_n
sp_gone:
        movi8   r0, 0
        stb     r0, [r6+P_LIFE]
        movi8   r0, 0xFF
        stb     r0, [r6+P_DX]
sp_n:   addi    r6, PREC
        inc     r7
        cmpi8   r7, NSPARK
        bcc     sp_out
        jmp     sp_l
sp_out: pop     r4, r5, r6, r7
        ret

; town: dark houses along the bottom with a few lit windows.
town:   push    r4, r5, r6
        movi8   r5, 0
tw_l:   sys     RANDOM          ; a house: width 20-35, height 15-44
        andi    r0, 15
        addi    r0, 20
        mov     r6, r0
        sys     RANDOM
        andi    r0, 31
        addi    r0, 15
        mov     r3, r0
        movi8   r1, 240
        sub     r1, r3
        mov     r0, r5
        mov     r2, r6
        addq    r2, -2
        movi8   r4, 59
        push    r1, r3
        sys     BMP_FILL
        pop     r1, r3
        mov     r0, r5          ; two windows
        addq    r0, 5
        addq    r1, 6
        movi8   r2, 3
        movi8   r3, 4
        movi8   r4, 220
        push    r1
        sys     BMP_FILL
        pop     r1
        mov     r0, r5
        add     r0, r6
        addi    r0, -10
        movi8   r2, 3
        movi8   r3, 4
        sys     BMP_FILL
        add     r5, r6
        cmpi    r5, 320
        bcs     tw_l
        pop     r4, r5, r6
        ret

keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     ky_out
        cmpi8   r1, KEY_ESCAPE
        bne     ky_sp
        movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT
ky_sp:  cmpi8   r1, KEY_SPACE
        bne     keys
        call    launch
        bra     keys
ky_out: ret

timer:      .word 10
bsize:      .word 0
t_title:    .asciz "FIREWORK  Space: a rocket  knob: more"
; each hue: bright to dark (palette cube)
fade:       .byte 203, 167, 88, 52
            .byte 214, 172, 94, 58
            .byte 227, 185, 100, 58
            .byte 83, 77, 28, 22
            .byte 87, 80, 30, 23
            .byte 105, 62, 60, 17
            .byte 207, 170, 90, 53
            .byte 231, 188, 102, 59
rockets:    .zero RREC * NROCKET
sparks:     .zero PREC * NSPARK
