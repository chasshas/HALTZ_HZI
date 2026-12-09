; VOXEL: flying over an island, drawn by the CPU the way early-90s flight games did it (a
; "voxel" landscape). The land is a 128 x 128 height map (tools/gen_voxel.py). For each of
; the 160 columns of the view the program walks out along the ray, 43 steps from near to far;
; at each step it reads the height there and works out where it lands on the screen
; (height / distance, with a table of 1 / distance). Whatever rises above what is already
; drawn in that column is painted, near to far, so near hills hide far ones. Colour: the
; height's band (sea, sand, grass, rock, snow), lit by the slope. The view is 160 x 100,
; shown at 2 x 2. About 200,000 instructions a frame.
; Left / right turn, up / down climb and dive; the stick too; the knob is the speed. Nobody
; flying: the demo flies itself. Esc quits.
;   python3 tools/gen_voxel.py
;   python3 tools/hzasm.py tools/vm-examples/voxel.s
;   build-sim/hzsim tools/vm-examples/voxel.hzp

        .title  "VOXEL"

FB         = 0x6000         ; 100 rows of 320 bytes (each pixel twice)
VIEW_W     = 160
VIEW_H     = 100
HOR        = 36             ; the horizon's row
NSTEPS     = 43
SKY        = 208            ; palette: 64 + band x 12 + light, sky 208-239
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_DOWN   = 0x51
KEY_UP     = 0x52

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r0, 64
        movi    r1, pal
        movi8   r2, 176
        sys     PALETTE
        movi8   r4, 0           ; the sky's colour for each row (words)
sk_l:   mov     r0, r4          ; 208 + row x 31 / 99, a deep blue at the top
        movi8   r1, 31
        mul     r0, r1
        movi8   r1, VIEW_H - 1
        divu    r0, r1
        addi    r0, SKY
        mov     r1, r0
        shlq    r1, 8
        or      r0, r1
        mov     r1, r4
        shlq    r1, 1
        addi    r1, skyrow
        st      r0, [r1]
        inc     r4
        cmpi8   r4, VIEW_H
        bcs     sk_l
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 26
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 28
        sys     LOCATE
        movi    r0, t_help
        sys     PRINT
        call    hide
        sys     TIME_MS
        sta     r0, [second]

frame:  call    controls
        call    fly
        call    render
        call    show
        sys     FRAME
        call    count_fps
        jmp     frame

; ---- flying ----

; controls: turn and climb from keys and stick (or the demo's own flying).
controls:
        sys     KEY_GET
        cmpq    r1, 0
        beq     ct_hold
        cmpi8   r1, KEY_ESCAPE
        bne     ct_k
        movi8   r0, 0
        sys     EXIT
ct_k:   movi8   r0, 0           ; any key: the player flies
        sta     r0, [demo]
        bra     controls
ct_hold:
        movi8   r4, 0           ; turn, climb this frame
        movi8   r5, 0
        movi8   r0, KEY_LEFT
        sys     KEY_HELD
        cmpq    r0, 0
        beq     ct_r
        addi    r4, -400
ct_r:   movi8   r0, KEY_RIGHT
        sys     KEY_HELD
        cmpq    r0, 0
        beq     ct_u
        addi    r4, 400
ct_u:   movi8   r0, KEY_UP
        sys     KEY_HELD
        cmpq    r0, 0
        beq     ct_d
        addq    r5, 2
ct_d:   movi8   r0, KEY_DOWN
        sys     KEY_HELD
        cmpq    r0, 0
        beq     ct_st
        addq    r5, -2
ct_st:  sys     STICK
        push    r1
        movi8   r1, 3
        divs    r0, r1
        add     r4, r0
        pop     r1
        movi    r0, 300
        divs    r1, r0
        add     r5, r1
        mov     r0, r4          ; anything: the player flies
        or      r0, r5
        beq     ct_demo
        movi8   r0, 0
        sta     r0, [demo]
ct_demo:
        lda     r0, [demo]
        cmpq    r0, 0
        beq     ct_apply
        lda     r0, [time]      ; the demo: a slow turn that changes side every 8 s
        inc     r0
        sta     r0, [time]
        movi    r4, 140
        andi    r0, 512
        beq     ct_apply
        movi    r4, -140
ct_apply:
        lda     r0, [heading]
        add     r0, r4
        sta     r0, [heading]
        lda     r0, [lift]      ; height over the ground: 16..120
        add     r0, r5
        cmpi8   r0, 16
        bge     ct_l1
        movi8   r0, 16
ct_l1:  cmpi8   r0, 120
        ble     ct_l2
        movi8   r0, 120
ct_l2:  sta     r0, [lift]
        ret

; fly: forward by the knob's speed; the camera rises and falls with the ground (smoothly).
fly:    sys     KNOB            ; speed: 40 + knob / 2 (8.8: a sixth of a cell up to a cell)
        shrq    r0, 1
        addi    r0, 40
        mov     r4, r0
        lda     r0, [heading]
        sys     SINCOS
        sarq    r0, 6
        sarq    r1, 6
        mul     r0, r4
        sarq    r0, 8
        mul     r1, r4
        sarq    r1, 8
        lda     r2, [posy]
        add     r2, r0
        sta     r2, [posy]
        lda     r2, [posx]
        add     r2, r1
        sta     r2, [posx]
        lda     r0, [posx]      ; the ground a few cells ahead and here: the higher
        lda     r1, [posy]
        call    ground
        push    r0
        lda     r0, [heading]
        sys     SINCOS
        sarq    r0, 4           ; four cells ahead (16384 / 16 = 1024: 4 cells in 8.8)
        sarq    r1, 4
        lda     r2, [posx]
        add     r1, r2
        lda     r2, [posy]
        add     r0, r2
        push    r0
        mov     r0, r1
        pop     r1
        call    ground
        pop     r1
        cmp     r0, r1
        bge     fl_g
        mov     r0, r1
fl_g:   lda     r1, [lift]      ; target = ground + lift; move an eighth of the way
        add     r0, r1
        lda     r1, [camh]
        sub     r0, r1
        sarq    r0, 3
        add     r1, r0
        sta     r1, [camh]
        ret

; ground: r0 = the height at (r0, r1) (8.8 map position).
ground: shrq    r0, 8
        andi    r0, 127
        shrq    r1, 8
        andi    r1, 127
        shlq    r1, 7
        add     r0, r1
        addi    r0, hmap
        ldb     r0, [r0]
        ret

; ---- drawing ----

; render: the 160 columns into FB.
render: push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [col]
rn_col: lda     r1, [col]       ; the ray: one cell a step along it (8.8)
        shlq    r1, 1
        addi    r1, colang
        ld      r0, [r1]
        lda     r1, [heading]
        add     r0, r1
        sys     SINCOS          ; r0 y part, r1 x part
        sarq    r0, 6
        sarq    r1, 6
        sta     r1, [ddx]
        sta     r0, [ddy]
        mov     r2, r1          ; start 3 cells out
        shlq    r2, 1
        add     r2, r1
        lda     r3, [posx]
        add     r3, r2
        sta     r3, [rx]
        mov     r2, r0
        shlq    r2, 1
        add     r2, r0
        lda     r3, [posy]
        add     r3, r2
        sta     r3, [ry]
        lda     r1, [col]       ; the pixel pointer at the bottom row
        shlq    r1, 1
        addi    r1, FB + (VIEW_H - 1) * 320
        sta     r1, [bot]
        movi8   r7, VIEW_H      ; ybuf: rows below it are drawn
        movi8   r6, 0           ; step
rn_step:
        lda     r0, [rx]        ; the map cell
        shrq    r0, 8
        andi    r0, 127
        lda     r1, [ry]
        shrq    r1, 8
        andi    r1, 127
        shlq    r1, 7
        add     r0, r1
        addi    r0, hmap
        ldb     r4, [r0]        ; r4 = height
        lda     r1, [camh]      ; y = HOR + (camh - h) / 4 x 552 / z / 4
        sub     r1, r4
        sarq    r1, 2
        mov     r2, r6
        shlq    r2, 1
        addi    r2, rzs
        ld      r2, [r2]
        mul     r1, r2
        sarq    r1, 2
        addi    r1, HOR
        cmp     r1, r7          ; above what is drawn?
        bge     rn_next
        cmpq    r1, 0
        bge     rn_y
        movi8   r1, 0
rn_y:   push    r1              ; the colour: band by height, light by the slope
        mov     r2, r0          ; (the cell one down and right)
        addi    r2, 129
        ldb     r2, [r2]
        mov     r3, r4
        sub     r3, r2
        sarq    r3, 1
        addq    r3, 6
        bpl     rn_l0
        movi8   r3, 0
rn_l0:  cmpi8   r3, 11
        ble     rn_l1
        movi8   r3, 11
rn_l1:  shrq    r4, 4
        addi    r4, bands
        ldb     r4, [r4]
        add     r4, r3
        mov     r0, r4          ; as a word: two pixels
        shlq    r0, 8
        or      r4, r0
        pop     r1
        mov     r3, r7          ; rows r1 .. ybuf - 1, from the bottom up
        sub     r3, r1
        mov     r7, r1
        lda     r2, [bot]
rn_px:  st      r4, [r2]
        addi    r2, -320
        dbnz    r3, rn_px
        sta     r2, [bot]
        cmpq    r7, 0
        beq     rn_sky
rn_next:
        mov     r0, r6          ; the next step: z goes up by 1, 2 or 4
        addi    r0, shifts
        ldb     r0, [r0+1]
        lda     r1, [ddx]
        shl     r1, r0
        lda     r2, [rx]
        add     r2, r1
        sta     r2, [rx]
        lda     r1, [ddy]
        shl     r1, r0
        lda     r2, [ry]
        add     r2, r1
        sta     r2, [ry]
        inc     r6
        cmpi8   r6, NSTEPS
        bcc     ff0_326
        jmp     rn_step
ff0_326:
rn_sky: cmpq    r7, 0           ; the sky above
        beq     rn_done
        lda     r1, [col]
        shlq    r1, 1
        addi    r1, FB
        movi    r2, skyrow
rn_s:   ld      r0, [r2]
        st      r0, [r1]
        addq    r2, 2
        addi    r1, 320
        dbnz    r7, rn_s
rn_done:
        lda     r0, [col]
        inc     r0
        sta     r0, [col]
        cmpi8   r0, VIEW_W
        bcc     rn_out
        jmp     rn_col
rn_out: pop     r4, r5, r6, r7
        ret

; show: the 100 rows to the GPU, each twice.
show:   push    r4, r5, r6
        movi    r6, FB
        movi8   r5, 0
sh_row: movi8   r0, 0
        mov     r1, r5
        mov     r2, r6
        movi    r3, 320
        sys     BMP_PIXELS
        movi8   r0, 0
        mov     r1, r5
        movi    r2, 320
        movi8   r3, 1
        movi8   r4, 0
        push    r5
        inc     r5
        sys     BMP_COPY
        pop     r5
        addi    r6, 320
        addq    r5, 2
        cmpi8   r5, 2 * VIEW_H
        bcs     sh_row
        pop     r4, r5, r6
        ret

; ---- text ----

count_fps:
        lda     r0, [frames]
        inc     r0
        sta     r0, [frames]
        sys     TIME_MS
        lda     r1, [second]
        sub     r0, r1
        cmpi    r0, 1000
        bcs     cf_out
        lda     r0, [second]
        addi    r0, 1000
        sta     r0, [second]
        movi    r0, 0x000D
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 29
        sys     LOCATE
        lda     r0, [frames]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_fps
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 27
        sys     LOCATE
        movi    r0, t_alt
        sys     PRINT
        lda     r0, [camh]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_head
        sys     PRINT
        lda     r0, [heading]   ; degrees: heading x 360 / 65536 = (heading >> 7) x 45 / 64
        shrq    r0, 7
        movi8   r1, 45
        mul     r0, r1
        shrq    r0, 6
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        lda     r0, [demo]
        cmpq    r0, 0
        beq     cf_h
        movi    r0, t_demo
        sys     PRINT
cf_h:   call    hide
        movi8   r0, 0
        sta     r0, [frames]
cf_out: ret

hide:   push    r0, r1, r2
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r0, r1, r2
        ret

posx:       .word 64 * 256
posy:       .word 64 * 256
heading:    .word 0
camh:       .word 120
lift:       .word 70
demo:       .word 1
time:       .word 0
frames:     .word 0
second:     .word 0
col:        .word 0
ddx:        .word 0
ddy:        .word 0
rx:         .word 0
ry:         .word 0
bot:        .word 0
t_title:    .asciz "VOXEL  a landscape drawn ray by ray"
t_help:     .asciz "<- -> turn  Up/Down climb  knob: speed"
t_fps:      .asciz " frames/s"
t_alt:      .asciz "altitude "
t_head:     .asciz "  dir "
t_pad:      .asciz "   "
t_demo:     .asciz " DEMO"
; height band (height / 16) -> its first palette entry (64 + band x 12)
bands:      .byte 64, 64, 64, 76, 88, 100, 112, 124, 124, 136, 148, 148, 160, 172, 184, 196
; 552 / z for the 43 steps (z = 3..15, 16..46 by 2, 48..100 by 4), and the step to each z
rzs:        .word 184, 138, 110, 92, 79, 69, 61, 55, 50, 46, 42, 39, 37, 34, 31, 28, 25, 23
            .word 21, 20, 18, 17, 16, 15, 15, 14, 13, 13, 12, 12, 11, 10, 9, 9, 8, 8, 7, 7, 7
            .word 6, 6, 6, 6
shifts:     .byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1
            .byte 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0
skyrow:     .zero 2 * VIEW_H
pal:        .incbin "voxel/pal.bin"
colang:     .incbin "voxel/colang.bin"
hmap:       .incbin "voxel/height.bin"
