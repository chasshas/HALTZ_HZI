; BRICKS: knock out the wall with a ball and a bat. The wall is on the bitmap layer (a hit
; brick is one BMP_FILL), the ball is a sprite (moving it costs one small message), the bat is
; redrawn only when it moves. The ball's position and speed are fixed point; it moves along
; x and then along y (10.6 fixed point: 320 pixels need 9 bits), so a brick hit from the side sends it back sideways. Where it meets the
; bat sets the angle. A new wall, faster, when one is cleared; three balls.
; The program knob is the bat, like the paddle controllers of the first video games; the
; arrows (A D) and the stick work too. Nobody playing: the CPU plays (DEMO). Esc quits.
; The best score is kept in the save area.
;   python3 tools/hzasm.py tools/vm-examples/bricks.s
;   build-sim/hzsim tools/vm-examples/bricks.hzp

        .title  "BRICKS"

LEFT       = 16             ; the field: x 16..303, y 24..239
RIGHT      = 304
TOP        = 24
BCOLS      = 12
BROWS      = 6
BW         = 24             ; brick pitch (22 x 8 drawn)
BH         = 10
BY0        = 48             ; first row's y
BAT_Y      = 222
BAT_W      = 40
BAT_H      = 6
BALL_R     = 3
NONE16     = 0x7FFF         ; the bat isn't drawn
LAYERS_BMP_SPR_TEXT = 0x0D
SPR_BALL   = 0x80
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_A      = 0x04
KEY_D      = 0x07
SFX_CLICK  = 1
SFX_KEY    = 2
SFX_OK     = 3
SFX_COIN   = 5
SFX_POWER  = 7
SFX_HIT    = 12
VOICE_B    = 1

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_SPR_TEXT
        sys     LAYERS
        movi8   r0, 1
        movi    r1, ball_pat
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
        sys     KNOB
        sta     r0, [knob_was]

new_game:
        movi8   r0, 0
        sta     r0, [score]
        sta     r0, [level]
        sta     r0, [restart]
        movi8   r0, 3
        sta     r0, [lives]
new_wall:
        call    wall
        call    serve
loop:   sys     FRAME
        call    input
        lda     r0, [restart]
        cmpq    r0, 0
        bne     new_game
        call    bat
        lda     r0, [held]      ; the ball waits on the bat for a moment
        cmpq    r0, 0
        beq     lp_fly
        dec     r0
        sta     r0, [held]
        call    stick_ball
        bra     loop
lp_fly: call    fly             ; twice a frame: smoother, and no tunnelling
        call    fly
        call    show_ball
        lda     r0, [left]
        cmpq    r0, 0
        bne     lp_out
        lda     r0, [level]     ; wall cleared
        inc     r0
        sta     r0, [level]
        movi8   r0, SFX_POWER
        movi8   r1, VOICE_B
        sys     SFX
        bra     new_wall
lp_out: lda     r0, [ball_y]    ; lost?
        cmpi    r0, 240 * 64
        bcs     loop
        movi8   r0, SFX_HIT
        movi8   r1, VOICE_B
        sys     SFX
        lda     r0, [lives]
        dec     r0
        sta     r0, [lives]
        call    status
        lda     r0, [lives]
        cmpq    r0, 0
        beq     over
        call    serve
        bra     loop
over:   call    game_over
        jmp     new_game

; ---- the wall ----

; wall: the field and a new wall (pattern by level).
wall:   push    r4, r5, r6, r7
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi8   r0, 0           ; clear, the frame
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 0
        sys     BMP_FILL
        movi8   r0, LEFT - 4
        movi8   r1, TOP - 4
        movi    r2, RIGHT - LEFT + 8
        movi8   r3, 4
        movi8   r4, 8
        sys     BMP_FILL
        movi8   r0, LEFT - 4
        movi8   r1, TOP - 4
        movi8   r2, 4
        movi    r3, 240 - TOP + 4
        sys     BMP_FILL
        movi    r0, RIGHT
        movi8   r1, TOP - 4
        movi8   r2, 4
        movi    r3, 240 - TOP + 4
        sys     BMP_FILL
        lda     r0, [level]     ; the pattern: one word a row, bit 11 = column 0
        andi    r0, 3
        movi8   r1, BROWS * 2
        mul     r0, r1
        addi    r0, patterns
        mov     r6, r0
        movi8   r0, 0
        sta     r0, [left]
        movi8   r7, 0           ; row
wl_row: ld      r5, [r6]
        movi8   r4, 0           ; column
wl_col: movi    r0, 0x800
        shr     r0, r4
        and     r0, r5
        beq     wl_set
        movi8   r0, 1
        lda     r1, [left]
        inc     r1
        sta     r1, [left]
wl_set: mov     r1, r7          ; bricks[row x 12 + col]
        movi8   r2, BCOLS
        mul     r1, r2
        add     r1, r4
        addi    r1, bricks
        stb     r0, [r1]
        mov     r0, r4
        mov     r1, r7
        call    draw_brick
        inc     r4
        cmpi8   r4, BCOLS
        bcs     wl_col
        addq    r6, 2
        inc     r7
        cmpi8   r7, BROWS
        bcs     wl_row
        movi    r0, NONE16
        sta     r0, [bat_drawn]
        call    status
        pop     r4, r5, r6, r7
        ret

; draw_brick: brick (col r0, row r1) as it is now (gone: black). Keeps r4-r7.
draw_brick:
        push    r4
        mov     r2, r1          ; is it there?
        movi8   r3, BCOLS
        mul     r2, r3
        add     r2, r0
        addi    r2, bricks
        ldb     r2, [r2]
        movi8   r4, 0
        cmpq    r2, 0
        beq     db_c
        mov     r4, r1          ; its colour by row
        addi    r4, row_colours
        ldb     r4, [r4]
db_c:   movi8   r2, BW          ; x = LEFT + col x 24, y = BY0 + row x 10
        mul     r0, r2
        addi    r0, LEFT + 1
        movi8   r2, BH
        mul     r1, r2
        addi    r1, BY0
        movi8   r2, BW - 2
        movi8   r3, BH - 2
        sys     BMP_FILL
        pop     r4
        ret

; ---- the ball ----

; serve: the ball sits on the bat for a second, then goes up.
serve:  movi8   r0, 60
        sta     r0, [held]
        lda     r0, [level]     ; speed: 1.5 + level / 4 pixels a half frame (10.6)
        movi8   r1, 16
        mul     r0, r1
        addi    r0, 96
        cmpi    r0, 225
        bls     sv_s
        movi    r0, 225
sv_s:   sta     r0, [speed]
        sys     RANDOM          ; up, a little left or right
        andi    r0, 31
        addi    r0, -16
        sta     r0, [vx]
        lda     r0, [speed]
        neg     r0
        sta     r0, [vy]
        call    stick_ball
        ret

; stick_ball: the ball on the bat's middle.
stick_ball:
        lda     r0, [bat_x]
        addi    r0, BAT_W // 2
        shlq    r0, 6
        sta     r0, [ball_x]
        movi    r0, (BAT_Y - BALL_R - 1) * 64
        sta     r0, [ball_y]
        jmp     show_ball

; show_ball: the sprite where the ball is (its middle at 7, 7 in the pattern).
show_ball:
        push    r4
        movi8   r0, 0
        lda     r1, [ball_x]
        sarq    r1, 6
        addq    r1, -7
        lda     r2, [ball_y]
        sarq    r2, 6
        addq    r2, -7
        movi8   r3, 1
        movi8   r4, SPR_BALL
        sys     SPRITE_SET
        pop     r4
        ret

; fly: half a frame of flight: x, then y, each with walls, bricks and the bat.
fly:    push    r4, r5
        lda     r4, [ball_x]    ; x
        lda     r0, [vx]
        add     r4, r0
        mov     r0, r4
        sarq    r0, 6
        cmpi8   r0, LEFT + BALL_R
        bge     fx_r
        movi    r4, (LEFT + BALL_R) * 64
        bra     fx_bounce
fx_r:   cmpi    r0, RIGHT - BALL_R
        blt     fx_brick
        movi    r4, (RIGHT - BALL_R - 1) * 64
fx_bounce:
        lda     r0, [vx]
        neg     r0
        sta     r0, [vx]
        call    click
        bra     fx_done
fx_brick:
        mov     r0, r4          ; the edge it moves with
        sarq    r0, 6
        movi8   r1, BALL_R
        lda     r2, [vx]
        cmpq    r2, 0
        bge     fx_e
        neg     r1
fx_e:   add     r0, r1
        lda     r1, [ball_y]
        sarq    r1, 6
        call    hit_brick
        cmpq    r0, 0
        beq     fx_done
        lda     r0, [vx]        ; bounced off its side: back to the old x
        neg     r0
        sta     r0, [vx]
        lda     r4, [ball_x]
fx_done:
        sta     r4, [ball_x]
        lda     r5, [ball_y]    ; y
        lda     r0, [vy]
        add     r5, r0
        mov     r0, r5
        sarq    r0, 6
        cmpi8   r0, TOP + BALL_R
        bge     fy_bat
        movi    r5, (TOP + BALL_R) * 64
        lda     r0, [vy]
        neg     r0
        sta     r0, [vy]
        call    click
        bra     fy_done
fy_bat: lda     r1, [vy]        ; going down onto the bat?
        cmpq    r1, 0
        ble     fy_brick
        cmpi8   r0, BAT_Y - BALL_R
        blt     fy_brick
        cmpi8   r0, BAT_Y + BAT_H
        bge     fy_brick
        lda     r1, [ball_x]
        sarq    r1, 6
        lda     r2, [bat_x]
        sub     r1, r2          ; where on the bat: -3 .. BAT_W + 3
        cmpi    r1, -BALL_R
        blt     fy_brick
        cmpi8   r1, BAT_W + BALL_R
        bgt     fy_brick
        call    bat_bounce
        movi    r5, (BAT_Y - BALL_R - 1) * 64
        bra     fy_done
fy_brick:
        lda     r0, [ball_x]
        sarq    r0, 6
        mov     r1, r5
        sarq    r1, 6
        movi8   r2, BALL_R
        lda     r3, [vy]
        cmpq    r3, 0
        bge     fy_e
        neg     r2
fy_e:   add     r1, r2
        call    hit_brick
        cmpq    r0, 0
        beq     fy_done
        lda     r0, [vy]
        neg     r0
        sta     r0, [vy]
        lda     r5, [ball_y]
fy_done:
        sta     r5, [ball_y]
        pop     r4, r5
        ret

; bat_bounce: r1 = where the ball met the bat (0 .. BAT_W): the further out, the flatter.
bat_bounce:
        addi    r1, -(BAT_W // 2) ; -20 .. 20
        lda     r0, [speed]     ; vx = speed x offset / 24
        mul     r0, r1
        movi8   r1, 24
        divs    r0, r1
        sta     r0, [vx]
        lda     r0, [speed]     ; vy = -speed (at least half of it up)
        neg     r0
        sta     r0, [vy]
        lda     r0, [vx]        ; vx not more than 1.5 x speed
        lda     r1, [speed]
        mov     r2, r1
        shrq    r2, 1
        add     r1, r2
        cmp     r0, r1
        ble     bb_l
        mov     r0, r1
bb_l:   neg     r1
        cmp     r0, r1
        bge     bb_s
        mov     r0, r1
bb_s:   sta     r0, [vx]
        movi8   r0, SFX_CLICK
        movi8   r1, VOICE_B
        sys     SFX
        ret

; hit_brick: the brick at pixel (r0, r1), if any, goes. r0 = 1 if there was one.
hit_brick:
        addi    r1, -BY0        ; row
        bmi     hb_no
        movi8   r2, BH
        divu    r1, r2
        cmpi8   r1, BROWS
        bcc     hb_no
        addi    r0, -LEFT       ; column
        bmi     hb_no
        movi8   r2, BW
        divu    r0, r2
        cmpi8   r0, BCOLS
        bcc     hb_no
        mov     r2, r1
        movi8   r3, BCOLS
        mul     r2, r3
        add     r2, r0
        addi    r2, bricks
        ldb     r3, [r2]
        cmpq    r3, 0
        beq     hb_no
        movi8   r3, 0           ; it goes
        stb     r3, [r2]
        push    r1
        call    draw_brick
        pop     r1
        lda     r0, [left]
        dec     r0
        sta     r0, [left]
        movi8   r0, BROWS       ; points: higher rows more
        sub     r0, r1
        lda     r1, [score]
        add     r1, r0
        sta     r1, [score]
        lda     r0, [speed]     ; a little faster every hit
        addq    r0, 1
        cmpi    r0, 250
        bcc     hb_sp
        sta     r0, [speed]
hb_sp:  movi8   r0, SFX_KEY
        movi8   r1, VOICE_B
        sys     SFX
        call    status
        movi8   r0, 1
        ret
hb_no:  movi8   r0, 0
        ret

click:  movi8   r0, SFX_CLICK
        movi8   r1, VOICE_B
        sys     SFX
        ret

; ---- the bat ----

; input: keys, stick and knob move the bat; the first touch ends the demo.
input:  sys     KEY_GET
        cmpq    r1, 0
        beq     in_hold
        cmpi8   r1, KEY_ESCAPE
        bne     in_k
        movi8   r0, 0
        sys     EXIT
in_k:   call    player
        bra     input
in_hold:
        movi8   r4, 0           ; r4 = the move this frame
        movi8   r0, KEY_LEFT
        call    held2
        cmpq    r0, 0
        beq     in_r
        addi    r4, -6
in_r:   movi8   r0, KEY_RIGHT
        call    held2
        cmpq    r0, 0
        beq     in_st
        addq    r4, 6
in_st:  sys     STICK
        movi8   r1, 120
        divs    r0, r1
        add     r4, r0
        cmpq    r4, 0
        beq     in_knob
        call    player
        lda     r0, [bat_x]
        add     r0, r4
        sta     r0, [bat_x]
in_knob:
        sys     KNOB            ; the knob turned: the bat goes where it points
        lda     r1, [knob_was]
        mov     r2, r0
        sub     r2, r1
        bpl     in_kp
        neg     r2
in_kp:  cmpq    r2, 3
        bcs     in_demo
        sta     r0, [knob_was]
        push    r0
        call    player
        pop     r0
        movi    r1, RIGHT - LEFT - BAT_W
        mul     r0, r1
        movi    r1, 255
        divu    r0, r1
        addi    r0, LEFT
        sta     r0, [bat_x]
in_demo:
        lda     r0, [demo]      ; the demo: the bat follows the ball, aiming a little
        cmpq    r0, 0
        beq     in_clamp
        lda     r0, [ball_x]
        sarq    r0, 6
        lda     r1, [aim]
        add     r0, r1
        addi    r0, -(BAT_W // 2)
        lda     r1, [bat_x]     ; at most 7 pixels a frame
        sub     r0, r1
        cmpi8   r0, 7
        ble     in_d1
        movi8   r0, 7
in_d1:  cmpi    r0, -7
        bge     in_d2
        movi    r0, -7
in_d2:  add     r1, r0
        sta     r1, [bat_x]
in_clamp:
        lda     r0, [bat_x]
        cmpi8   r0, LEFT
        bge     in_c1
        movi8   r0, LEFT
in_c1:  cmpi    r0, RIGHT - BAT_W
        ble     in_c2
        movi    r0, RIGHT - BAT_W
in_c2:  sta     r0, [bat_x]
        ret

; held2: r0 = 1 if HID key r0 (or its letter: A for left, D for right) is held.
held2:  push    r0
        sys     KEY_HELD
        mov     r1, r0
        pop     r0
        cmpq    r1, 0
        bne     h2_yes
        movi8   r1, KEY_A
        cmpi8   r0, KEY_LEFT
        beq     h2_k
        movi8   r1, KEY_D
h2_k:   mov     r0, r1
        sys     KEY_HELD
        ret
h2_yes: movi8   r0, 1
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

; bat: the bat drawn again if it moved.
bat:    push    r4
        lda     r0, [bat_x]
        lda     r1, [bat_drawn]
        cmp     r0, r1
        beq     bt_out
        cmpi    r1, NONE16
        beq     bt_new
        mov     r0, r1          ; the old one goes
        movi8   r1, BAT_Y
        movi8   r2, BAT_W
        movi8   r3, BAT_H
        movi8   r4, 0
        sys     BMP_FILL
bt_new: lda     r0, [bat_x]
        sta     r0, [bat_drawn]
        movi8   r1, BAT_Y
        movi8   r2, BAT_W
        movi8   r3, BAT_H
        movi8   r4, 9
        sys     BMP_FILL
        lda     r0, [bat_x]
        addq    r0, 2
        movi8   r1, BAT_Y + 1
        movi8   r2, BAT_W - 4
        movi8   r3, 2
        movi8   r4, 1
        sys     BMP_FILL
        sys     RANDOM          ; the demo aims somewhere new each time
        andi    r0, 31
        addi    r0, -16
        sta     r0, [aim]
bt_out: pop     r4
        ret

; ---- text ----

status: movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 0
        sys     LOCATE
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        lda     r0, [score]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_best
        sys     PRINT
        lda     r0, [best]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_balls
        sys     PRINT
        lda     r0, [lives]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        lda     r0, [demo]
        cmpq    r0, 0
        beq     ss_h
        movi    r0, 0x0006
        sys     COLOR
        movi8   r0, 6
        movi8   r1, 25
        sys     LOCATE
        movi    r0, t_demo
        sys     PRINT
ss_h:   movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

game_over:
        push    r4
        movi8   r0, 15
        movi8   r1, 17
        sys     LOCATE
        movi    r0, 0x1002
        sys     COLOR
        movi    r0, t_over
        sys     PRINT
        lda     r0, [demo]
        cmpq    r0, 0
        bne     go_w
        lda     r0, [score]
        lda     r1, [best]
        cmp     r0, r1
        bls     go_w
        sta     r0, [best]
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_WRITE
        movi8   r0, SFX_OK
        movi8   r1, VOICE_B
        sys     SFX
go_w:   movi8   r4, 150
go_l:   sys     FRAME
        sys     KEY_GET
        cmpi8   r1, KEY_ESCAPE
        bne     go_n
        movi8   r0, 0
        sys     EXIT
go_n:   dbnz    r4, go_l
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        pop     r4
        ret

demo:       .word 1
restart:    .word 0
score:      .word 0
best:       .word 0
lives:      .word 3
level:      .word 0
left:       .word 0
held:       .word 0
speed:      .word 96
vx:         .word 0
vy:         .word 0
ball_x:     .word 0
ball_y:     .word 0
bat_x:      .word 140
bat_drawn:  .word NONE16
knob_was:   .word 0
aim:        .word 0
row_colours: .byte 2, 10, 5, 3, 6, 14
; wall patterns: 6 rows, one word each (bit 11 = the left column)
patterns:   .word 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF
            .word 0x0F0, 0x3FC, 0xFFF, 0xFFF, 0x3FC, 0x0F0
            .word 0xF0F, 0xF0F, 0x0F0, 0x0F0, 0xF0F, 0xF0F
            .word 0xAAA, 0x555, 0xAAA, 0x555, 0xAAA, 0x555
t_title:    .asciz "BRICKS  "
t_best:     .asciz "  best "
t_balls:    .asciz "  balls "
t_pad:      .asciz "   "
t_demo:     .asciz "DEMO - turn the knob to play"
t_over:     .asciz "GAME OVER"
; a ball: 7 x 7, its middle at (7, 7) of the 16 x 16 pattern (bank 0: white, light grey)
ball_pat:   .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0x99, 0x90, 0, 0, 0
            .byte 0, 0, 0x09, 0x11, 0x19, 0, 0, 0
            .byte 0, 0, 0x91, 0x11, 0x11, 0x90, 0, 0
            .byte 0, 0, 0x91, 0x11, 0x11, 0x90, 0, 0
            .byte 0, 0, 0x91, 0x11, 0x11, 0x90, 0, 0
            .byte 0, 0, 0x09, 0x11, 0x19, 0, 0, 0
            .byte 0, 0, 0, 0x99, 0x90, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
            .byte 0, 0, 0, 0, 0, 0, 0, 0
bricks:     .zero BCOLS * BROWS
