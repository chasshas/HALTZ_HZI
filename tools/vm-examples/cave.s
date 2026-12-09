; CAVE: one button. Hold any key (or the stick's button, or push the stick up) and the ship
; climbs; let go and it falls. The cave scrolls by: every frame one BMP_COPY moves the whole
; picture 2 pixels left on the GPU, and the program draws only the new 2-pixel column on the
; right (rock, air, rock, now and then a rock in the middle). The cave narrows as you go.
; The distance is the score; the best is kept in the save area. Nobody playing: the CPU flies
; (DEMO), looking a few columns ahead. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/cave.s
;   build-sim/hzsim tools/vm-examples/cave.hzp

        .title  "CAVE"

NCOL       = 160            ; 2-pixel columns on the screen
RING       = 256            ; the columns kept: a ring (screen column c = head - 160 + c)
SHIP_COL   = 30             ; the ship's column from the left
SHIP_X     = SHIP_COL * 2
TOP_Y      = 12             ; the cave lives in rows 12..239 (the top row is text)
LAYERS_BMP_SPR_TEXT = 0x0D
SPR_SHIP   = 0x80
KEY_ESCAPE = 0x29
SFX_OK     = 3
SFX_HIT    = 12
SFX_COIN   = 5
VOICE_B    = 1

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_SPR_TEXT
        sys     LAYERS
        movi8   r0, 1
        movi    r1, ship_pat
        sys     PATTERN_LOAD
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_READ
        cmpq    r0, 0
        beq     hb
        movi8   r0, 0
        sta     r0, [best]
hb:     movi8   r0, 1
        sta     r0, [demo]

new_game:
        call    setup
loop:   sys     FRAME
        call    input
        lda     r0, [restart]
        cmpq    r0, 0
        bne     new_game
        call    scroll
        call    ship
        cmpq    r0, 0
        beq     loop
        call    crash
        bra     new_game

; ---- the cave ----

setup:  push    r4, r5
        movi8   r0, 0
        sta     r0, [restart]
        sta     r0, [dist]
        sta     r0, [dist + 2]
        sta     r0, [head]
        sta     r0, [vy]
        movi    r0, 120 * 16    ; ship y (12.4)
        sta     r0, [sy]
        movi8   r0, 70          ; the gap: middle, half height
        sta     r0, [gap_h]
        movi8   r0, 125
        sta     r0, [mid]
        movi8   r0, 0
        sta     r0, [drift]
        sta     r0, [rock_t]
        movi8   r0, 0           ; clear
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 0
        sys     BMP_FILL
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi8   r5, NCOL        ; a full cave to start with
su_c:   call    next_column
        lda     r0, [head]      ; and draw it in place
        dec     r0
        andi    r0, RING - 1
        mov     r1, r0
        call    draw_column     ; column index r0 at screen column r1
        dbnz    r5, su_c
        call    status
        pop     r4, r5
        ret

; next_column: makes column [head] (top, bottom, rock top, rock bottom), head + 1.
next_column:
        push    r4
        lda     r0, [dist]      ; narrower as it goes: 70 .. 34 (every 64 columns 1 less)
        shrq    r0, 6
        neg     r0
        addi    r0, 70
        cmpi8   r0, 34
        bge     nc_h
        movi8   r0, 34
nc_h:   sta     r0, [gap_h]
        sys     RANDOM          ; the middle wanders: drift changes a little, the middle by it
        andi    r0, 3
        addq    r0, -1          ; -1, 0, 1, 2 ... make it -1..1 and a little pull to 125
        cmpq    r0, 2
        bne     nc_d
        movi8   r0, 0
nc_d:   lda     r1, [drift]
        add     r1, r0
        cmpq    r1, 3
        ble     nc_d1
        movi8   r1, 3
nc_d1:  cmpq    r1, -3
        bge     nc_d2
        movi    r1, -3
nc_d2:  sta     r1, [drift]
        lda     r0, [mid]
        add     r0, r1
        lda     r2, [gap_h]     ; keep the gap on the screen
        mov     r3, r2
        addi    r3, TOP_Y + 4
        cmp     r0, r3
        bge     nc_m1
        mov     r0, r3
        movi8   r1, 1
        sta     r1, [drift]
nc_m1:  mov     r3, r2
        neg     r3
        addi    r3, 236
        cmp     r0, r3
        ble     nc_m2
        mov     r0, r3
        movi    r1, -1
        sta     r1, [drift]
nc_m2:  sta     r0, [mid]
        lda     r4, [head]      ; store it
        shlq    r4, 2
        addi    r4, cols
        sub     r0, r2
        stb     r0, [r4]        ; top
        lda     r0, [mid]
        add     r0, r2
        stb     r0, [r4+1]      ; bottom
        movi8   r0, 0           ; a rock in the middle now and then (6 columns wide)
        stb     r0, [r4+2]
        stb     r0, [r4+3]
        lda     r0, [rock_t]
        cmpq    r0, 0
        beq     nc_new
        dec     r0
        sta     r0, [rock_t]
        cmpq    r0, 6
        bcc     nc_out
        cmpq    r0, 5           ; the rock's first column: where in the gap
        bne     nc_rock
        sys     RANDOM
        andi    r0, 31
        addi    r0, -16
        lda     r1, [gap_h]     ; at most gap - 12 from the middle
        addi    r1, -12
        cmp     r0, r1
        ble     nc_r1
        mov     r0, r1
nc_r1:  neg     r1
        cmp     r0, r1
        bge     nc_r2
        mov     r0, r1
nc_r2:  lda     r1, [mid]
        add     r0, r1
        addi    r0, -7
        sta     r0, [rock_y]
nc_rock:
        lda     r0, [rock_y]
        stb     r0, [r4+2]
        addi    r0, 14
        stb     r0, [r4+3]
        bra     nc_out
nc_new: sys     RANDOM          ; the next rock: 40-103 columns away
        andi    r0, 63
        addi    r0, 40
        sta     r0, [rock_t]
nc_out: lda     r0, [head]
        inc     r0
        andi    r0, RING - 1
        sta     r0, [head]
        pop     r4
        ret

; draw_column: column index r0 of the ring drawn at screen column r1 (2 pixels wide).
draw_column:
        push    r4, r5, r6, r7
        mov     r7, r0
        shlq    r7, 2
        addi    r7, cols
        mov     r6, r1
        shlq    r6, 1           ; x
        mov     r5, r0          ; colour: stripes of the rock
        andi    r5, 7
        addi    r5, rock_colours
        ldb     r5, [r5]
        mov     r0, r6          ; rock from the top
        movi8   r1, TOP_Y
        movi8   r2, 2
        ldb     r3, [r7]
        addi    r3, -TOP_Y
        mov     r4, r5
        sys     BMP_FILL
        mov     r0, r6          ; air
        ldb     r1, [r7]
        movi8   r2, 2
        ldb     r3, [r7+1]
        sub     r3, r1
        movi8   r4, 0
        sys     BMP_FILL
        mov     r0, r6          ; rock to the bottom
        ldb     r1, [r7+1]
        movi8   r2, 2
        movi    r3, 240
        sub     r3, r1
        mov     r4, r5
        sys     BMP_FILL
        ldb     r1, [r7+2]      ; a rock
        cmpq    r1, 0
        beq     dc_out
        mov     r0, r6
        movi8   r2, 2
        ldb     r3, [r7+3]
        sub     r3, r1
        movi8   r4, 10
        sys     BMP_FILL
dc_out: pop     r4, r5, r6, r7
        ret

; scroll: the picture 2 pixels left (GPU), a new column on the right, the distance + 1.
scroll: push    r4, r5
        movi8   r0, 2
        movi8   r1, TOP_Y
        movi    r2, 318
        movi8   r3, 240 - TOP_Y
        movi8   r4, 0
        movi8   r5, TOP_Y
        sys     BMP_COPY
        call    next_column
        lda     r0, [head]
        dec     r0
        andi    r0, RING - 1
        movi8   r1, NCOL - 1
        call    draw_column
        lda     r0, [dist]
        inc     r0
        sta     r0, [dist]
        andi    r0, 15
        bne     sc_out
        call    status
sc_out: pop     r4, r5
        ret

; ---- the ship ----

; ship: thrust or fall, the sprite, the walls. r0 = 1 if it hit something.
ship:   lda     r0, [vy]        ; 12.4 fixed point: gravity 6 a frame, thrust -12
        addq    r0, 6
        lda     r1, [thrust]
        cmpq    r1, 0
        beq     sh_v
        addi    r0, -12
sh_v:   cmpi8   r0, 64          ; at most 4 pixels a frame
        ble     sh_v1
        movi8   r0, 64
sh_v1:  cmpi    r0, -64
        bge     sh_v2
        movi    r0, -64
sh_v2:  sta     r0, [vy]
        lda     r1, [sy]
        add     r1, r0
        sta     r1, [sy]
        push    r4
        movi8   r0, 0           ; the sprite (8 x 8 ship in the middle of 16 x 16)
        movi8   r1, SHIP_X - 8
        lda     r2, [sy]
        sarq    r2, 4
        addq    r2, -8
        movi8   r3, 1
        movi8   r4, SPR_SHIP
        sys     SPRITE_SET
        pop     r4
        lda     r0, [head]      ; the column under the ship's nose: head - (160 - 34)
        addi    r0, SHIP_COL + 4 - NCOL
        andi    r0, RING - 1
        shlq    r0, 2
        addi    r0, cols
        lda     r1, [sy]
        sarq    r1, 4           ; ship y; its half height 3
        ldb     r2, [r0]        ; above the top or below the bottom?
        addq    r2, 3
        cmp     r1, r2
        blt     sh_hit
        ldb     r2, [r0+1]
        addq    r2, -3
        cmp     r1, r2
        bgt     sh_hit
        ldb     r2, [r0+2]      ; in a rock?
        cmpq    r2, 0
        beq     sh_ok
        addq    r2, -3
        cmp     r1, r2
        blt     sh_ok
        ldb     r2, [r0+3]
        addq    r2, 3
        cmp     r1, r2
        bgt     sh_ok
sh_hit: movi8   r0, 1
        ret
sh_ok:  movi8   r0, 0
        ret

; input: thrust from any key held, a press (8 frames), the stick; the demo flies itself.
input:  sys     KEY_GET
        cmpq    r1, 0
        beq     in_hold
        cmpi8   r1, KEY_ESCAPE
        bne     in_k
        movi8   r0, 0
        sys     EXIT
in_k:   call    player
        movi8   r0, 8
        sta     r0, [press]
        bra     input
in_hold:
        movi8   r2, 0           ; thrust?
        lda     r0, [press]
        cmpq    r0, 0
        beq     in_held
        dec     r0
        sta     r0, [press]
        movi8   r2, 1
in_held:
        push    r2
        movi8   r0, 0x2C        ; Space, up arrow held
        sys     KEY_HELD
        pop     r2
        or      r2, r0
        push    r2
        movi8   r0, 0x52
        sys     KEY_HELD
        pop     r2
        or      r2, r0
        push    r2
        sys     STICK
        mov     r3, r2
        pop     r2
        cmpq    r3, 0
        bne     in_st
        cmpi    r1, 400
        ble     in_set
in_st:  push    r2
        call    player
        pop     r2
        movi8   r2, 1
in_set: lda     r0, [demo]
        cmpq    r0, 0
        beq     in_out
        call    autopilot
        mov     r2, r0
in_out: sta     r2, [thrust]
        ret

; autopilot: r0 = thrust if the ship is below where it should be. Where: the middle of the
; gap 14 columns ahead; or, if a rock comes within 36 columns, the middle of the bigger room
; beside it.
autopilot:
        push    r4, r5
        lda     r4, [head]      ; the column 14 ahead: the gap's middle
        addi    r4, SHIP_COL + 14 - NCOL
        andi    r4, RING - 1
        shlq    r4, 2
        addi    r4, cols
        ldb     r1, [r4]
        ldb     r2, [r4+1]
        add     r1, r2
        shrq    r1, 1
        lda     r4, [head]      ; a rock ahead?
        addi    r4, SHIP_COL - 2 - NCOL
        movi8   r5, 38
ap_scan:
        mov     r0, r4
        andi    r0, RING - 1
        shlq    r0, 2
        addi    r0, cols
        ldb     r2, [r0+2]
        cmpq    r2, 0
        bne     ap_rock
        inc     r4
        dbnz    r5, ap_scan
        bra     ap_t
ap_rock:
        ldb     r3, [r0]        ; room above: rock top - gap top; below: gap bottom - rock bottom
        sub     r2, r3
        ldb     r3, [r0+1]
        ldb     r5, [r0+3]
        sub     r3, r5
        cmp     r2, r3
        bls     ap_low
        ldb     r1, [r0]        ; above it
        ldb     r2, [r0+2]
        add     r1, r2
        shrq    r1, 1
        bra     ap_t
ap_low: ldb     r1, [r0+3]      ; below it
        ldb     r2, [r0+1]
        add     r1, r2
        shrq    r1, 1
ap_t:   lda     r0, [sy]        ; where it will be: y + vy x 6
        lda     r2, [vy]
        movi8   r3, 6
        mul     r2, r3
        add     r0, r2
        sarq    r0, 4
        cmp     r0, r1
        movi8   r0, 0
        ble     ap_out
        movi8   r0, 1
ap_out: pop     r4, r5
        ret

; player: someone touched a control: in the demo, a new game for the player.
player: lda     r0, [demo]
        cmpq    r0, 0
        beq     pl_out
        movi8   r0, 0
        sta     r0, [demo]
        movi8   r0, 1
        sta     r0, [restart]
        movi8   r0, SFX_OK
        movi8   r1, VOICE_B
        sys     SFX
pl_out: ret

; crash: a sound, the best kept, a pause.
crash:  push    r4, r5
        movi8   r0, SFX_HIT
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, 3
        movi8   r1, 255
        movi8   r2, 60
        movi8   r3, 0
        movi    r4, 400
        movi8   r5, 0
        sys     LED
        movi8   r0, 14
        movi8   r1, 14
        sys     LOCATE
        movi    r0, 0x1002
        sys     COLOR
        movi    r0, t_crash
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        lda     r0, [demo]
        cmpq    r0, 0
        bne     cr_w
        lda     r0, [dist]
        lda     r1, [best]
        cmp     r0, r1
        bls     cr_w
        sta     r0, [best]
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_WRITE
cr_w:   movi8   r4, 120
cr_l:   sys     FRAME
        sys     KEY_GET
        cmpi8   r1, KEY_ESCAPE
        bne     cr_n
        movi8   r0, 0
        sys     EXIT
cr_n:   dbnz    r4, cr_l
        pop     r4, r5
        ret

status: movi    r0, 0x1005
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        lda     r0, [dist]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_best
        sys     PRINT
        lda     r0, [best]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_demo
        lda     r1, [demo]
        cmpq    r1, 0
        bne     st_d
        movi    r0, t_play
st_d:   sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

demo:       .word 1
restart:    .word 0
best:       .word 0
dist:       .word 0, 0
head:       .word 0
sy:         .word 0
vy:         .word 0
thrust:     .word 0
press:      .word 0
gap_h:      .word 70
mid:        .word 125
drift:      .word 0
rock_t:     .word 0
rock_y:     .word 0
rock_colours: .byte 101, 101, 137, 137, 101, 65, 65, 101
t_title:    .asciz " CAVE "
t_best:     .asciz " best "
t_demo:     .asciz "  DEMO: hold a key"
t_play:     .asciz "  hold: up        "
t_crash:    .asciz " CRASH! "
; the ship: 8 x 8 in the middle of 16 x 16 (bank 0: white, light blue, orange)
ship_pat:   .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0x11, 0x10, 0, 0, 0, 0
            .byte 0, 0, 0x01, 0xEE, 0x10, 0, 0, 0
            .byte 0, 0, 0xA1, 0x1E, 0xE1, 0x10, 0, 0
            .byte 0, 0, 0xAA, 0x11, 0x11, 0x11, 0, 0
            .byte 0, 0, 0xA1, 0x11, 0x11, 0x10, 0, 0
            .byte 0, 0, 0x01, 0x11, 0x10, 0, 0, 0
            .byte 0, 0, 0x11, 0x10, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
cols:       .zero RING * 4
