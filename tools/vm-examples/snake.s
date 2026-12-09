; SNAKE: a game on the tile layer (20 x 15 tiles of 16 x 16 pixels). Arrows, W A S D or the
; stick steer; each apple makes the snake two longer (and every fourth a little faster).
; The best score is kept in the save area (in flash on HZI+), so it survives power-off.
; Nobody playing: the snake plays itself (DEMO) and heads for the apples, until an arrow key
; or the stick takes over; the demo's scores don't count. Esc: quit.
; The snake is a ring buffer of 256 cells (body: x, y bytes; head and tail indexes); occ
; marks every cell that is wall or snake, so a move is checked with one LDB.
;   python3 tools/hzasm.py tools/vm-examples/snake.s
;   build-sim/hzsim tools/vm-examples/snake.hzp

        .title  "SNAKE"

MAP_W      = 20             ; cells across (the occ map)
T_WALL     = 1              ; tile patterns (palette bank 0: the system colours)
T_BODY     = 2
T_HEAD     = 3
T_APPLE    = 4
LAYERS_TILES_TEXT = 0x0A
X_MIN      = 1              ; the field: x 1..18, y 2..13
Y_MIN      = 2
FIELD_W    = 18
FIELD_H    = 12
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_SPACE  = 0x2C
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_DOWN   = 0x51
KEY_UP     = 0x52
SFX_KEY    = 2
SFX_COIN   = 5
SFX_HIT    = 12
SFX_OK     = 3
LED_FLASH  = 3
START_SPEED = 8             ; frames a move

start:  sys     GFX_INIT
        movi8   r0, 0           ; the backdrop: dark green
        movi    r1, backdrop
        movi8   r2, 1
        sys     PALETTE
        movi8   r0, T_WALL      ; patterns 1-4
        movi    r1, patterns
        push    r4
        movi8   r4, 4
pl:     push    r0, r1
        sys     PATTERN_LOAD
        pop     r0, r1
        inc     r0
        addi    r1, 128
        dbnz    r4, pl
        pop     r4
        movi8   r0, LAYERS_TILES_TEXT
        sys     LAYERS
        movi8   r0, 0           ; the best score from the save area (none: 0)
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_READ
        cmpq    r0, 0
        beq     have_best
        movi8   r0, 0
        sta     r0, [best]
have_best:
        movi8   r0, 1
        sta     r0, [demo]

new_game:
        call    setup
loop:   sys     FRAME
        call    input
        lda     r0, [timer]
        dec     r0
        sta     r0, [timer]
        bne     loop
        lda     r0, [speed]
        sta     r0, [timer]
        call    move
        cmpq    r0, 0
        beq     loop
        call    game_over
        bra     new_game

quit:   movi8   r0, 0
        sys     EXIT

; ---- setting up ----

setup:  push    r4, r5
        movi8   r0, 0           ; empty map
        movi8   r1, 0
        movi8   r2, 32
        movi8   r3, 32
        movi8   r4, 0
        sys     TILE_FILL
        movi    r4, occ         ; empty occ
        movi    r5, 300
su_clr: movi8   r0, 0
        stb     r0, [r4]
        inc     r4
        dbnz    r5, su_clr
        movi8   r4, 0           ; walls: rows 1 and 14
su_row: mov     r0, r4
        movi8   r1, 1
        call    wall
        mov     r0, r4
        movi8   r1, 14
        call    wall
        inc     r4
        cmpi8   r4, MAP_W
        bcs     su_row
        movi8   r4, 2           ; columns 0 and 19
su_col: movi8   r0, 0
        mov     r1, r4
        call    wall
        movi8   r0, 19
        mov     r1, r4
        call    wall
        inc     r4
        cmpi8   r4, 14
        bcs     su_col
        movi8   r4, 0           ; the snake: 3 cells at y 7, x 4..6, going right
su_body:
        mov     r0, r4
        addq    r0, 4
        movi8   r1, 7
        mov     r5, r4
        shlq    r5, 1
        addi    r5, body
        stb     r0, [r5]
        stb     r1, [r5+1]
        movi8   r2, T_BODY
        cmpq    r4, 2
        bne     su_tile
        movi8   r2, T_HEAD
su_tile:
        call    put
        inc     r4
        cmpq    r4, 3
        bcs     su_body
        movi8   r0, 2
        sta     r0, [head]
        movi8   r0, 0
        sta     r0, [tail]
        sta     r0, [dir]
        sta     r0, [next_dir]
        sta     r0, [grow]
        sta     r0, [score]
        movi8   r0, START_SPEED
        sta     r0, [speed]
        sta     r0, [timer]
        call    place_food
        call    draw_status
        pop     r4, r5
        ret

; wall: a wall tile at (r0, r1).
wall:   movi8   r2, T_WALL
; put: tile r2 at (r0, r1); occ = 1 unless it is empty or an apple. Keeps r4-r7.
put:    push    r4
        push    r0, r1
        mov     r4, r1          ; occ[y * 20 + x]
        shlq    r4, 2
        add     r4, r1
        shlq    r4, 2
        add     r4, r0
        addi    r4, occ
        movi8   r0, 1
        cmpq    r2, 0
        beq     put_free
        cmpq    r2, T_APPLE
        bne     put_occ
put_free:
        movi8   r0, 0
put_occ:
        stb     r0, [r4]
        pop     r0, r1
        mov     r4, r2          ; TILE_FILL x, y, 1, 1, entry
        movi8   r2, 1
        movi8   r3, 1
        sys     TILE_FILL
        pop     r4
        ret

; cell: r0 = occ at (r0, r1).
cell:   push    r2
        mov     r2, r1
        shlq    r2, 2
        add     r2, r1
        shlq    r2, 2
        add     r2, r0
        addi    r2, occ
        ldb     r0, [r2]
        pop     r2
        ret

place_food:
pf_try: sys     RANDOM
        movi8   r1, FIELD_W
        modu    r0, r1
        addq    r0, X_MIN
        push    r0
        sys     RANDOM
        movi8   r1, FIELD_H
        modu    r0, r1
        addq    r0, Y_MIN
        mov     r1, r0
        pop     r0
        push    r0, r1
        call    cell
        mov     r2, r0
        pop     r0, r1
        cmpq    r2, 0
        bne     pf_try
        sta     r0, [food_x]
        sta     r1, [food_y]
        movi8   r2, T_APPLE
        call    put
        ret

; ---- playing ----

; input: keys and stick set next_dir; the first one ends the demo.
input:  sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     in_stick
        cmpi8   r1, KEY_ESCAPE
        bne     in_key
        jmp     quit
in_key: movi8   r2, 0
        cmpi8   r1, KEY_RIGHT
        beq     in_dir
        cmpi8   r0, 'd'
        beq     in_dir
        inc     r2
        cmpi8   r1, KEY_DOWN
        beq     in_dir
        cmpi8   r0, 's'
        beq     in_dir
        inc     r2
        cmpi8   r1, KEY_LEFT
        beq     in_dir
        cmpi8   r0, 'a'
        beq     in_dir
        inc     r2
        cmpi8   r1, KEY_UP
        beq     in_dir
        cmpi8   r0, 'w'
        beq     in_dir
        bra     input
in_dir: mov     r0, r2
        call    steer
        bra     input
in_stick:
        sys     STICK           ; r0 x, r1 y (up +), -1000..1000
        movi8   r2, 0
        cmpi    r0, 600
        bgt     in_sdir
        movi8   r2, 2
        cmpi    r0, -600
        blt     in_sdir
        movi8   r2, 3
        cmpi    r1, 600
        bgt     in_sdir
        movi8   r2, 1
        cmpi    r1, -600
        blt     in_sdir
        ret
in_sdir:
        mov     r0, r2
; steer: a player chose direction r0 (never straight back).
steer:  push    r0
        lda     r0, [demo]
        cmpq    r0, 0
        beq     st_play
        movi8   r0, 0           ; the demo ends: the player has this snake now
        sta     r0, [demo]
        call    draw_status
st_play:
        pop     r0
        lda     r1, [dir]
        xor     r1, r0
        cmpq    r1, 2
        beq     st_out
        sta     r0, [next_dir]
st_out: ret

; move: one step. r0 = 1 if the snake hit something.
move:   push    r4, r5, r6, r7
        lda     r0, [demo]
        cmpq    r0, 0
        beq     mv_go
        call    autopilot
mv_go:  lda     r0, [next_dir]
        sta     r0, [dir]
        shlq    r0, 1
        lda     r6, [head]
        mov     r7, r6
        shlq    r7, 1
        addi    r7, body
        ldb     r4, [r7]        ; the head now
        ldb     r5, [r7+1]
        mov     r1, r0
        addi    r1, dxs
        ld      r1, [r1]
        add     r4, r1          ; the new head
        addi    r0, dys
        ld      r0, [r0]
        add     r5, r0
        mov     r0, r4
        mov     r1, r5
        call    cell
        cmpq    r0, 0
        beq     mv_free
        movi8   r0, 1           ; crash
        pop     r4, r5, r6, r7
        ret
mv_free:
        ldb     r0, [r7]        ; the old head becomes body
        ldb     r1, [r7+1]
        movi8   r2, T_BODY
        call    put
        inc     r6
        zxb     r6
        sta     r6, [head]
        mov     r7, r6
        shlq    r7, 1
        addi    r7, body
        stb     r4, [r7]
        stb     r5, [r7+1]
        mov     r0, r4
        mov     r1, r5
        movi8   r2, T_HEAD
        call    put
        lda     r0, [food_x]    ; an apple?
        cmp     r0, r4
        bne     mv_tail
        lda     r0, [food_y]
        cmp     r0, r5
        bne     mv_tail
        call    eat
mv_tail:
        lda     r0, [grow]
        cmpq    r0, 0
        beq     mv_cut
        dec     r0
        sta     r0, [grow]
        bra     mv_ok
mv_cut: lda     r6, [tail]
        mov     r7, r6
        shlq    r7, 1
        addi    r7, body
        ldb     r0, [r7]
        ldb     r1, [r7+1]
        movi8   r2, 0
        call    put
        inc     r6
        zxb     r6
        sta     r6, [tail]
mv_ok:  movi8   r0, 0
        pop     r4, r5, r6, r7
        ret

eat:    lda     r0, [grow]
        addq    r0, 2
        sta     r0, [grow]
        lda     r0, [score]
        inc     r0
        sta     r0, [score]
        andi    r0, 3           ; every 4 apples a little faster
        bne     eat_fast
        lda     r0, [speed]
        cmpq    r0, 3
        bls     eat_fast
        dec     r0
        sta     r0, [speed]
eat_fast:
        movi8   r0, SFX_COIN
        movi8   r1, 1
        sys     SFX
        push    r4, r5
        movi8   r0, LED_FLASH   ; a yellow flash
        movi8   r1, 255
        movi8   r2, 200
        movi8   r3, 0
        movi8   r4, 120
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        call    place_food
        call    draw_status
        ret

; autopilot: next_dir = the free way that gets closest to the apple; a way into a cell with
; no free cell next to it counts as far.
autopilot:
        push    r4, r5, r6, r7
        movi    r6, 0xFFFF      ; the best distance
        lda     r7, [dir]       ; the best way (straight on, if none is free)
        sta     r7, [ap_best]
        movi8   r7, 0           ; the way being tried
ap_way: lda     r0, [dir]
        xor     r0, r7
        cmpq    r0, 2
        beq     ap_next         ; not back
        lda     r2, [head]
        shlq    r2, 1
        addi    r2, body
        ldb     r4, [r2]
        ldb     r5, [r2+1]
        mov     r0, r7
        shlq    r0, 1
        mov     r1, r0
        addi    r1, dxs
        ld      r1, [r1]
        add     r4, r1
        addi    r0, dys
        ld      r0, [r0]
        add     r5, r0
        mov     r0, r4
        mov     r1, r5
        call    cell
        cmpq    r0, 0
        bne     ap_next         ; wall or snake
        lda     r0, [food_x]    ; |dx| + |dy| to the apple
        sub     r0, r4
        bpl     ap_dx
        neg     r0
ap_dx:  lda     r1, [food_y]
        sub     r1, r5
        bpl     ap_dy
        neg     r1
ap_dy:  add     r0, r1
        push    r0
        call    exits           ; r0 = free cells around (r4, r5)
        mov     r1, r0
        pop     r0
        cmpq    r1, 0
        bne     ap_cmp
        addi    r0, 200         ; a dead end
ap_cmp: cmp     r0, r6
        bcc     ap_next
        mov     r6, r0
        sta     r7, [ap_best]
ap_next:
        inc     r7
        cmpq    r7, 4
        bcs     ap_way
        lda     r0, [ap_best]
        sta     r0, [next_dir]
        pop     r4, r5, r6, r7
        ret

; exits: r0 = how many of the 4 cells around (r4, r5) are free.
exits:  push    r6
        movi8   r6, 0
        mov     r0, r4
        inc     r0
        mov     r1, r5
        call    ex_one
        mov     r0, r4
        dec     r0
        mov     r1, r5
        call    ex_one
        mov     r0, r4
        mov     r1, r5
        inc     r1
        call    ex_one
        mov     r0, r4
        mov     r1, r5
        dec     r1
        call    ex_one
        mov     r0, r6
        pop     r6
        ret
ex_one: call    cell
        cmpq    r0, 0
        bne     ex_out
        inc     r6
ex_out: ret

; game_over: sound, red flash, the best score saved if beaten, then a pause (a key ends it).
game_over:
        push    r4, r5
        movi8   r0, SFX_HIT
        movi8   r1, 1
        sys     SFX
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 0
        movi8   r3, 0
        movi    r4, 600
        movi8   r5, 0
        sys     LED
        movi8   r0, 14
        movi8   r1, 15
        sys     LOCATE
        movi    r0, 0x1002      ; red on black
        sys     COLOR
        movi    r0, over_text
        sys     PRINT
        call    hide
        lda     r0, [demo]      ; the demo's scores don't count
        cmpq    r0, 0
        bne     go_wait
        lda     r0, [score]
        lda     r1, [best]
        cmp     r0, r1
        bls     go_wait
        sta     r0, [best]
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_WRITE
        movi8   r0, 13
        movi8   r1, 16
        sys     LOCATE
        movi    r0, 0x1005
        sys     COLOR
        movi    r0, best_text
        sys     PRINT
        call    hide
        movi8   r0, SFX_OK
        movi8   r1, 0
        sys     SFX
go_wait:
        movi8   r4, 150         ; 2.5 s, or a key after the first second
go_loop:
        sys     FRAME
        sys     KEY_GET
        cmpq    r1, 0
        beq     go_next
        cmpi8   r1, KEY_ESCAPE
        beq     go_quit
        cmpi8   r4, 90
        bcc     go_next         ; too soon: a key still held from the game
        movi8   r0, 0           ; a key: the player plays the next game
        sta     r0, [demo]
        bra     go_done
go_next:
        dbnz    r4, go_loop
go_done:
        movi    r0, 0x0001      ; transparent again for CLS
        sys     COLOR
        sys     CLS
        pop     r4, r5
        ret
go_quit:
        jmp     quit

; draw_status: score and best on row 0, the help (or DEMO) on row 1.
draw_status:
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        lda     r0, [score]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, best_label
        sys     PRINT
        lda     r0, [best]
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, 0x000E
        sys     COLOR
        movi    r0, help_text
        lda     r1, [demo]
        cmpq    r1, 0
        beq     ds_help
        movi    r0, 0x000D
        sys     COLOR
        movi    r0, demo_text
ds_help:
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

head:       .word 0
tail:       .word 0
dir:        .word 0
next_dir:   .word 0
grow:       .word 0
score:      .word 0
best:       .word 0
speed:      .word 0
timer:      .word 0
demo:       .word 0
food_x:     .word 0
food_y:     .word 0
ap_best:    .word 0
dxs:        .word 1, 0, -1, 0   ; right, down, left, up
dys:        .word 0, 1, 0, -1
backdrop:   .word 0x0180        ; dark green (RGB565)
title_text: .asciz " SNAKE   score "
best_label: .asciz "   best "
help_text:  .asciz "arrows, W A S D or stick   Esc: quit"
demo_text:  .asciz "DEMO - an arrow key or the stick: play"
over_text:  .asciz " GAME OVER "
best_text:  .asciz " NEW BEST! "

patterns:
; wall
        .byte   0xBB, 0xBB, 0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB   ; NNNNNNNOdNNNNNNN
        .byte   0xBA, 0xAA, 0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB   ; NOOONNNOdNOOONNN
        .byte   0xBA, 0xAA, 0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB   ; NOOONNNOdNOOONNN
        .byte   0xBB, 0xBB, 0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB   ; NNNNNNNOdNNNNNNN
        .byte   0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88   ; dddddddddddddddd
        .byte   0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB, 0xA8, 0xBB   ; NNNOdNNNNNNNOdNN
        .byte   0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB, 0xA8, 0xBA   ; NNNOdNOOONNNOdNO
        .byte   0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB, 0xA8, 0xBA   ; NNNOdNOOONNNOdNO
        .byte   0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB, 0xA8, 0xBB   ; NNNOdNNNNNNNOdNN
        .byte   0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88   ; dddddddddddddddd
        .byte   0xBB, 0xBB, 0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB   ; NNNNNNNOdNNNNNNN
        .byte   0xBA, 0xAA, 0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB   ; NOOONNNOdNOOONNN
        .byte   0xBA, 0xAA, 0xBB, 0xBA, 0x8B, 0xAA, 0xAB, 0xBB   ; NOOONNNOdNOOONNN
        .byte   0xBB, 0xBB, 0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB   ; NNNNNNNOdNNNNNNN
        .byte   0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88   ; dddddddddddddddd
        .byte   0xBB, 0xBA, 0x8B, 0xBB, 0xBB, 0xBB, 0xA8, 0xBB   ; NNNOdNNNNNNNOdNN
; body
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
        .byte   0x00, 0x03, 0x33, 0x33, 0x33, 0x33, 0x30, 0x00   ; ...GGGGGGGGGG...
        .byte   0x00, 0x3D, 0xDD, 0xD3, 0x33, 0x33, 0x33, 0x00   ; ..GLLLLGGGGGGG..
        .byte   0x03, 0xDD, 0xDD, 0xDD, 0x33, 0x33, 0x33, 0x30   ; .GLLLLLLGGGGGGG.
        .byte   0x03, 0xDD, 0xD3, 0x33, 0x33, 0x33, 0x33, 0x30   ; .GLLLGGGGGGGGGG.
        .byte   0x03, 0xDD, 0x33, 0x33, 0x33, 0x33, 0x33, 0x30   ; .GLLGGGGGGGGGGG.
        .byte   0x03, 0xD3, 0x33, 0x3D, 0xD3, 0x33, 0x33, 0x30   ; .GLGGGGLLGGGGGG.
        .byte   0x03, 0x33, 0x33, 0xDD, 0xDD, 0x33, 0x33, 0x30   ; .GGGGGLLLLGGGGG.
        .byte   0x03, 0x33, 0x33, 0xDD, 0xDD, 0x33, 0x33, 0x30   ; .GGGGGLLLLGGGGG.
        .byte   0x03, 0x33, 0x33, 0x3D, 0xD3, 0x33, 0x38, 0x30   ; .GGGGGGLLGGGGdG.
        .byte   0x03, 0x33, 0x33, 0x33, 0x33, 0x33, 0x38, 0x30   ; .GGGGGGGGGGGGdG.
        .byte   0x03, 0x33, 0x33, 0x33, 0x33, 0x33, 0x88, 0x30   ; .GGGGGGGGGGGddG.
        .byte   0x03, 0x33, 0x33, 0x33, 0x33, 0x38, 0x83, 0x30   ; .GGGGGGGGGGddGG.
        .byte   0x00, 0x33, 0x33, 0x33, 0x38, 0x88, 0x83, 0x00   ; ..GGGGGGGddddG..
        .byte   0x00, 0x03, 0x33, 0x33, 0x33, 0x33, 0x30, 0x00   ; ...GGGGGGGGGG...
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
; head
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
        .byte   0x00, 0x00, 0xDD, 0xDD, 0xDD, 0xDD, 0x00, 0x00   ; ....LLLLLLLL....
        .byte   0x00, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0x00   ; ..LLLLLLLLLLLL..
        .byte   0x0D, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xD0   ; .LLLLLLLLLLLLLL.
        .byte   0x0D, 0xD1, 0x11, 0xDD, 0xDD, 0x11, 0x1D, 0xD0   ; .LLWWWLLLLWWWLL.
        .byte   0xDD, 0x11, 0xFF, 0x1D, 0xD1, 0x1F, 0xF1, 0xDD   ; LLWWKKWLLWWKKWLL
        .byte   0xDD, 0x11, 0xFF, 0x1D, 0xD1, 0x1F, 0xF1, 0xDD   ; LLWWKKWLLWWKKWLL
        .byte   0xDD, 0xD1, 0x11, 0xDD, 0xDD, 0x11, 0x1D, 0xDD   ; LLLWWWLLLLWWWLLL
        .byte   0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD   ; LLLLLLLLLLLLLLLL
        .byte   0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD   ; LLLLLLLLLLLLLLLL
        .byte   0xDD, 0xD3, 0xDD, 0xDD, 0xDD, 0xDD, 0x3D, 0xDD   ; LLLGLLLLLLLLGLLL
        .byte   0x0D, 0xDD, 0x33, 0x33, 0x33, 0x33, 0xDD, 0xD0   ; .LLLGGGGGGGGLLL.
        .byte   0x0D, 0xDD, 0xDD, 0xD2, 0x2D, 0xDD, 0xDD, 0xD0   ; .LLLLLLRRLLLLLL.
        .byte   0x00, 0xDD, 0xDD, 0xD2, 0x2D, 0xDD, 0xDD, 0x00   ; ..LLLLLRRLLLLL..
        .byte   0x00, 0x00, 0xDD, 0xDD, 0xDD, 0xDD, 0x00, 0x00   ; ....LLLLLLLL....
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................
; apple
        .byte   0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00   ; .........G......
        .byte   0x00, 0x00, 0x00, 0x00, 0x33, 0x30, 0x00, 0x00   ; ........GGG.....
        .byte   0x00, 0x00, 0x00, 0x0B, 0x30, 0x00, 0x00, 0x00   ; .......NG.......
        .byte   0x00, 0x00, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00   ; .......N........
        .byte   0x00, 0x00, 0x22, 0x2B, 0x22, 0x22, 0x00, 0x00   ; ....RRRNRRRR....
        .byte   0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x20, 0x00   ; ...RRRRRRRRRR...
        .byte   0x00, 0x22, 0x11, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RRWWRRRRRRRR..
        .byte   0x00, 0x21, 0x12, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RWWRRRRRRRRR..
        .byte   0x00, 0x21, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RWRRRRRRRRRR..
        .byte   0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RRRRRRRRRRRR..
        .byte   0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RRRRRRRRRRRR..
        .byte   0x00, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x00   ; ..RRRRRRRRRRRR..
        .byte   0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x20, 0x00   ; ...RRRRRRRRRR...
        .byte   0x00, 0x02, 0x22, 0x22, 0x22, 0x22, 0x20, 0x00   ; ...RRRRRRRRRR...
        .byte   0x00, 0x00, 0x22, 0x22, 0x02, 0x22, 0x00, 0x00   ; ....RRRR.RRR....
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................

occ:    .zero   300
body:   .zero   512             ; 256 cells: x, y
