; BLOCKS: a falling-block stacking game on the bitmap layer. Shapes of four cells fall into a
; well 12 cells wide and 20 high; fill a whole row and it goes, the rows above drop down (one
; BMP_COPY moves them on the GPU). Every 10 rows the level rises and the shapes fall faster.
; The best score is kept in the save area.
; Nobody playing: the CPU plays (DEMO). For every new shape it tries each turn and column,
; drops it, and rates the well: rows filled, height, holes and bumps (about 48 tries, 3,500
; instructions each); the panel on the right says how many. Any game key starts a game.
; Keys: left / right (A D) move, up (W X) turns, Z (Q) turns back, down (S) falls faster,
; Space drops, M music on / off, Esc quit. The stick moves, its button turns.
;   python3 tools/hzasm.py tools/vm-examples/blocks.s
;   build-sim/hzsim tools/vm-examples/blocks.hzp

        .title  "BLOCKS"

W          = 12             ; the well: 12 x 22 cells, rows 0-1 hidden above the top
H          = 22
TOP        = 2              ; first row on the screen
BX         = 94             ; pixel x of column 0; row r is at y = r * 11 - 12
CELL       = 11
NEXT_X     = 240            ; the next shape's box
NEXT_Y     = 30
C_BG       = 64             ; palette entries set by the program
C_GAP      = 65
C_GHOST    = 66
C_BORDER   = 67
C_FLASH    = 68
C_PIECE    = 67             ; shape k (1-7): main 67 + 3k, light +1, dark +2
V_GHOST    = 8              ; cell values for draw_cell besides 0 (empty) and 1-7
V_FLASH    = 9
V_DEAD     = 10
LOCK       = 30             ; frames on the ground before a shape locks
DAS        = 12             ; a held key repeats after 12 frames, then every 3
ARR        = 3
AI_PACE    = 5              ; the demo moves every 5 frames
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_SPACE  = 0x2C
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_DOWN   = 0x51
KEY_UP     = 0x52
KEY_A      = 0x04
KEY_D      = 0x07
KEY_S      = 0x16
SFX_CLICK  = 1
SFX_KEY    = 2
SFX_OK     = 3
SFX_COIN   = 5
SFX_POWER  = 7
SFX_HIT    = 12
LED_FLASH  = 3
VOICE_B    = 1

start:  sys     GFX_INIT
        movi8   r0, 0           ; colours: the backdrop, then 64-90
        movi    r1, pal0
        movi8   r2, 1
        sys     PALETTE
        movi8   r0, C_BG
        movi    r1, pal64
        movi8   r2, 27
        sys     PALETTE
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r0, 0           ; the best score (none: 0)
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_READ
        cmpq    r0, 0
        beq     have_best
        movi8   r0, 0
        sta     r0, [best]
have_best:
        movi8   r0, 1           ; voice A (music) quieter than the effects
        movi8   r1, 110
        sys     VOLUME
        movi8   r0, 1
        sta     r0, [demo]
        sta     r0, [music]

new_game:
        call    setup
        call    spawn
loop:   sys     FRAME
        call    input
        lda     r0, [restart]
        cmpq    r0, 0
        bne     new_game
        lda     r0, [demo]
        cmpq    r0, 0
        beq     play
        call    ai_step
play:   call    gravity
        cmpq    r0, 0
        beq     loop
        call    game_over
        bra     new_game

quit:   movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT

; ---- setting up ----

; setup: an empty well, the panels, the counters, a new bag of shapes.
setup:  push    r4, r5, r6
        movi8   r0, 0
        sta     r0, [restart]
        sta     r0, [score]
        sta     r0, [lines]
        sta     r0, [drawn_ok]
        sta     r0, [pending]
        sta     r0, [hold_l]
        sta     r0, [hold_r]
        sta     r0, [soft]
        sta     r0, [tries]
        movi8   r0, 1
        sta     r0, [level]
        movi    r4, board       ; empty board
        movi    r5, W * H
su_clr: movi8   r0, 0
        stb     r0, [r4]
        inc     r4
        dbnz    r5, su_clr
        movi    r0, 0x0001      ; text: transparent, cleared
        sys     COLOR
        sys     CLS
        movi8   r0, 0           ; the bitmap: clear
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 0
        sys     BMP_FILL
        movi8   r0, BX - 4      ; the well's frame, a dark ring, the grid
        movi8   r1, 6
        movi8   r2, 139
        movi8   r3, 227
        movi8   r4, C_BORDER
        sys     BMP_FILL
        movi8   r0, BX - 2
        movi8   r1, 8
        movi8   r2, 135
        movi8   r3, 223
        movi8   r4, 0
        sys     BMP_FILL
        movi8   r0, BX - 1
        movi8   r1, 9
        movi8   r2, 133
        movi8   r3, 221
        movi8   r4, C_GAP
        sys     BMP_FILL
        movi8   r0, NEXT_X - 6  ; the next box
        movi8   r1, NEXT_Y - 6
        movi8   r2, 56
        movi8   r3, 34
        movi8   r4, C_BORDER
        sys     BMP_FILL
        movi8   r0, NEXT_X - 5
        movi8   r1, NEXT_Y - 5
        movi8   r2, 54
        movi8   r3, 32
        movi8   r4, C_BG
        sys     BMP_FILL
        movi8   r6, TOP         ; every cell empty
su_row: movi8   r5, 0
su_col: mov     r0, r5
        mov     r1, r6
        movi8   r2, 0
        call    draw_cell
        inc     r5
        cmpi8   r5, W
        bcs     su_col
        inc     r6
        cmpi8   r6, H
        bcs     su_row
        call    new_bag
        call    bag_next
        sta     r0, [nkind]
        call    draw_panel
        call    draw_stats
        call    tune
        pop     r4, r5, r6
        ret

; tune: the music on voice A (looping), if it is on.
tune:   push    r4
        lda     r0, [music]
        cmpq    r0, 0
        beq     tu_off
        movi8   r0, 0           ; voice A, REPLACE | LOOP, 125 ms a tick
        movi8   r1, 3
        movi8   r2, 125
        movi    r3, melody
        movi8   r4, MELODY_N
        sys     NOTES
        pop     r4
        ret
tu_off: movi8   r0, 1
        sys     STOP
        pop     r4
        ret

; new_bag: the seven shapes in a random order (each comes once a bag).
new_bag:
        push    r4, r5
        movi    r4, bag
        movi8   r0, 1
nb_fill:
        stb     r0, [r4]
        inc     r4
        inc     r0
        cmpq    r0, 7
        ble     nb_fill
        movi8   r5, 6           ; Fisher-Yates: i = 6..1, swap bag[i] with bag[0..i]
nb_mix: sys     RANDOM
        mov     r1, r5
        inc     r1
        modu    r0, r1
        addi    r0, bag
        mov     r1, r5
        addi    r1, bag
        ldb     r2, [r0]
        ldb     r3, [r1]
        stb     r3, [r0]
        stb     r2, [r1]
        dbnz    r5, nb_mix
        movi8   r0, 0
        sta     r0, [bag_pos]
        pop     r4, r5
        ret

; bag_next: r0 = the next shape from the bag (a new bag when it is empty).
bag_next:
        lda     r0, [bag_pos]
        cmpq    r0, 7
        bcs     bn_take
        call    new_bag
        movi8   r0, 0
bn_take:
        mov     r1, r0
        inc     r1
        sta     r1, [bag_pos]
        addi    r0, bag
        ldb     r0, [r0]
        ret

; ---- cells and shapes ----

; bidx: r2 = address of board cell (col r0, row r1). Keeps r0, r1, r3.
bidx:   mov     r2, r1
        shlq    r2, 1
        add     r2, r1
        shlq    r2, 2
        add     r2, r0
        addi    r2, board
        ret

; shape_ptr: r3 = the 4 cells (dx, dy bytes) of shape [kind] in turn r2. Keeps r0-r2.
shape_ptr:
        lda     r3, [kind]
        dec     r3
        shlq    r3, 5
        push    r2
        shlq    r2, 3
        add     r3, r2
        pop     r2
        addi    r3, shapes
        ret

; collide: r0 = 1 if shape [kind] in turn r2 at (col r0, row r1) hits a wall, the floor or a
; cell, else 0. Keeps r4-r7.
collide:
        push    r4, r5, r6, r7
        mov     r6, r0
        mov     r7, r1
        call    shape_ptr
        movi8   r5, 4
co_l:   ldb     r0, [r3]
        add     r0, r6
        ldb     r1, [r3+1]
        add     r1, r7
        cmpi8   r0, W           ; unsigned: a negative column too
        bcc     co_hit
        cmpi8   r1, H
        bcc     co_hit
        call    bidx
        ldb     r2, [r2]
        cmpq    r2, 0
        bne     co_hit
        addq    r3, 2
        dbnz    r5, co_l
        movi8   r0, 0
        pop     r4, r5, r6, r7
        ret
co_hit: movi8   r0, 1
        pop     r4, r5, r6, r7
        ret

; place: board cells of shape [kind] in turn r2 at (r0, r1) = r3. Keeps r4-r7.
place:  push    r4, r5, r6, r7
        mov     r6, r0
        mov     r7, r1
        mov     r5, r3
        call    shape_ptr
        movi8   r4, 4
pl_l:   ldb     r0, [r3]
        add     r0, r6
        ldb     r1, [r3+1]
        add     r1, r7
        call    bidx
        stb     r5, [r2]
        addq    r3, 2
        dbnz    r4, pl_l
        pop     r4, r5, r6, r7
        ret

; draw_cell: cell (col r0, row r1) drawn as value r2 (0 empty, 1-7 a shape, V_GHOST,
; V_FLASH, V_DEAD). Hidden rows are skipped. Keeps r4-r7.
draw_cell:
        cmpq    r1, TOP
        bcc     dc_vis
        ret
dc_vis: push    r3
        movi8   r3, CELL
        mul     r0, r3
        addi    r0, BX
        mul     r1, r3
        addi    r1, -12
        pop     r3
; draw_px: the same at pixel (r0, r1). Keeps r4-r7.
draw_px:
        push    r4, r5, r6
        mov     r5, r0
        mov     r6, r1
        cmpq    r2, 0
        bne     dp_some
        jmp     dp_empty
dp_some:
        cmpi8   r2, V_GHOST
        beq     dp_ghost
        bcc     dp_flat
        mov     r4, r2          ; a shape: dark, light, main, a light dot
        shlq    r4, 1
        add     r4, r2
        addi    r4, C_PIECE
        push    r4
        addq    r4, 2
        movi8   r2, 10
        movi8   r3, 10
        sys     BMP_FILL
        pop     r4
        inc     r4
        mov     r0, r5
        mov     r1, r6
        movi8   r2, 9
        movi8   r3, 9
        sys     BMP_FILL
        dec     r4
        mov     r0, r5
        inc     r0
        mov     r1, r6
        inc     r1
        movi8   r2, 8
        movi8   r3, 8
        sys     BMP_FILL
        inc     r4
        mov     r0, r5
        addq    r0, 4
        mov     r1, r6
        addq    r1, 4
        movi8   r2, 2
        movi8   r3, 2
        sys     BMP_FILL
        bra     dp_out
dp_flat:
        movi8   r4, C_FLASH     ; V_FLASH white, V_DEAD the frame colour
        cmpi8   r2, V_FLASH
        beq     dp_fill
        movi8   r4, C_BORDER
dp_fill:
        movi8   r2, 10
        movi8   r3, 10
        sys     BMP_FILL
        bra     dp_out
dp_ghost:
        movi8   r4, C_GHOST     ; a hollow square
        movi8   r2, 10
        movi8   r3, 10
        sys     BMP_FILL
        mov     r0, r5
        inc     r0
        mov     r1, r6
        inc     r1
        movi8   r2, 8
        movi8   r3, 8
        movi8   r4, C_BG
        sys     BMP_FILL
        bra     dp_out
dp_empty:
        movi8   r4, C_BG
        movi8   r2, 10
        movi8   r3, 10
        sys     BMP_FILL
dp_out: pop     r4, r5, r6
        ret

; put_shape: draws shape [kind] in turn [rot] at column [px], row r1 as value r2, and writes
; the cells to r4 (col, row bytes; r4 moves on by 8). Keeps r5-r7.
put_shape:
        push    r5, r6, r7
        mov     r6, r1
        mov     r7, r2
        lda     r2, [rot]
        call    shape_ptr
        movi8   r5, 4
ps_l:   ldb     r0, [r3]
        lda     r1, [px]
        add     r0, r1
        ldb     r1, [r3+1]
        add     r1, r6
        stb     r0, [r4]
        stb     r1, [r4+1]
        addq    r4, 2
        push    r3
        mov     r2, r7
        call    draw_cell
        pop     r3
        addq    r3, 2
        dbnz    r5, ps_l
        pop     r5, r6, r7
        ret

; redraw: the shape and its ghost (where it would land) where they are now. The cells drawn
; last time are drawn again from the board first.
redraw: push    r4, r5, r6, r7
        lda     r0, [drawn_ok]
        cmpq    r0, 0
        beq     rd_new
        movi    r4, drawn
        movi8   r5, 8
rd_er:  ldb     r0, [r4]
        ldb     r1, [r4+1]
        call    bidx
        ldb     r2, [r2]
        call    draw_cell
        addq    r4, 2
        dbnz    r5, rd_er
rd_new: lda     r7, [py]        ; the ghost: as far down as it goes
rd_g:   lda     r0, [px]
        mov     r1, r7
        inc     r1
        lda     r2, [rot]
        call    collide
        cmpq    r0, 0
        bne     rd_gd
        inc     r7
        bra     rd_g
rd_gd:  movi    r4, drawn + 8
        mov     r1, r7
        movi8   r2, V_GHOST
        call    put_shape
        movi    r4, drawn
        lda     r1, [py]
        lda     r2, [kind]
        call    put_shape
        movi8   r0, 1
        sta     r0, [drawn_ok]
        movi8   r0, 0
        sta     r0, [dirty]
        pop     r4, r5, r6, r7
        ret

; ---- moving ----

; spawn: the next shape at the top. r0 = 1 if there is no room (game over).
spawn:  lda     r0, [nkind]
        sta     r0, [kind]
        call    bag_next
        sta     r0, [nkind]
        call    draw_next
        movi8   r0, 0
        sta     r0, [rot]
        sta     r0, [ground]
        sta     r0, [gtimer]
        sta     r0, [drawn_ok]
        movi8   r0, 4
        sta     r0, [px]
        movi8   r0, 1
        sta     r0, [py]
        movi8   r0, 4
        movi8   r1, 1
        movi8   r2, 0
        call    collide
        push    r0
        call    redraw
        pop     r0
        cmpq    r0, 0
        bne     sp_out
        lda     r0, [demo]
        cmpq    r0, 0
        beq     sp_out
        call    ai_plan
        movi8   r0, 0
sp_out: ret

; try_move: one column by r0 (-1 or 1). r0 = 0 if it moved.
try_move:
        push    r4
        mov     r4, r0
        lda     r0, [px]
        add     r0, r4
        lda     r1, [py]
        lda     r2, [rot]
        call    collide
        cmpq    r0, 0
        bne     tm_no
        lda     r0, [px]
        add     r0, r4
        sta     r0, [px]
        movi8   r0, 1
        sta     r0, [dirty]
        movi8   r0, 0
tm_no:  pop     r4
        ret

; try_turn: turn by r0 (1 = right, 3 = left), moving sideways if the wall is in the way.
; r0 = 0 if it turned.
try_turn:
        push    r4, r5
        lda     r4, [rot]
        add     r4, r0
        andi    r4, 3
        movi    r5, kicks
tt_k:   ldb     r0, [r5]
        cmpi8   r0, 0x80
        beq     tt_no
        sxb     r0
        lda     r1, [px]
        add     r0, r1
        push    r0
        lda     r1, [py]
        mov     r2, r4
        call    collide
        mov     r1, r0
        pop     r0
        cmpq    r1, 0
        beq     tt_ok
        inc     r5
        bra     tt_k
tt_ok:  sta     r0, [px]
        sta     r4, [rot]
        movi8   r0, 1
        sta     r0, [dirty]
        movi8   r0, SFX_KEY
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, 0
        pop     r4, r5
        ret
tt_no:  movi8   r0, 1
        pop     r4, r5
        ret

; try_down: one row down. r0 = 0 if it moved.
try_down:
        lda     r0, [px]
        lda     r1, [py]
        inc     r1
        lda     r2, [rot]
        call    collide
        cmpq    r0, 0
        bne     td_no
        lda     r0, [py]
        inc     r0
        sta     r0, [py]
        movi8   r0, 1
        sta     r0, [dirty]
        movi8   r0, 0
td_no:  ret

; slam: straight down; it locks at the next gravity call.
slam:   call    try_down
        cmpq    r0, 0
        beq     slam
        movi8   r0, 1
        sta     r0, [pending]
        ret

; gravity: the shape falls, locks after LOCK frames on the ground, full rows go, the next
; shape comes. r0 = 1 when the game is over.
gravity:
        lda     r0, [pending]
        cmpq    r0, 0
        bne     gr_land
        lda     r0, [gtimer]
        inc     r0
        sta     r0, [gtimer]
        lda     r1, [level]     ; frames a row: by level, 2 while falling faster
        addi    r1, speeds - 1
        ldb     r1, [r1]
        lda     r2, [soft]
        cmpq    r2, 0
        beq     gr_cmp
        movi8   r1, 2
gr_cmp: cmp     r0, r1
        bcs     gr_floor
        movi8   r0, 0
        sta     r0, [gtimer]
        call    try_down
gr_floor:
        lda     r0, [px]        ; on the ground?
        lda     r1, [py]
        inc     r1
        lda     r2, [rot]
        call    collide
        cmpq    r0, 0
        beq     gr_air
        lda     r0, [ground]
        inc     r0
        lda     r1, [soft]      ; falling faster: locks sooner
        cmpq    r1, 0
        beq     gr_g
        addq    r0, 3
gr_g:   sta     r0, [ground]
        cmpi8   r0, LOCK
        bcc     gr_land
        bra     gr_show
gr_air: movi8   r0, 0
        sta     r0, [ground]
gr_show:
        lda     r0, [dirty]
        cmpq    r0, 0
        beq     gr_ok
        call    redraw
gr_ok:  movi8   r0, 0
        ret
gr_land:
        movi8   r0, 0
        sta     r0, [pending]
        lda     r0, [dirty]     ; show it where it landed
        cmpq    r0, 0
        beq     gr_lock
        call    redraw
gr_lock:
        lda     r0, [px]
        lda     r1, [py]
        lda     r2, [rot]
        lda     r3, [kind]
        call    place
        movi8   r0, 0
        sta     r0, [drawn_ok]
        movi8   r0, SFX_CLICK
        movi8   r1, VOICE_B
        sys     SFX
        call    clear_lines
        call    add_score
        jmp     spawn

; clear_lines: full rows flash, then go; the rows above come down. r0 = how many.
clear_lines:
        push    r4, r5, r6, r7
        movi8   r7, 0           ; count
        movi8   r6, TOP
cl_find:
        movi8   r0, 0           ; row r6 full?
        mov     r1, r6
        call    bidx
        movi8   r5, W
cl_c:   ldb     r0, [r2]
        cmpq    r0, 0
        beq     cl_next
        inc     r2
        dbnz    r5, cl_c
        mov     r0, r7          ; full: remember it, flash it
        addi    r0, full_rows
        stb     r6, [r0]
        inc     r7
        movi8   r5, 0
cl_fl:  mov     r0, r5
        mov     r1, r6
        movi8   r2, V_FLASH
        call    draw_cell
        inc     r5
        cmpi8   r5, W
        bcs     cl_fl
cl_next:
        inc     r6
        cmpi8   r6, H
        bcs     cl_find
        cmpq    r7, 0
        bne     cl_have
        mov     r0, r7
        pop     r4, r5, r6, r7
        ret
cl_have:
        movi8   r4, 8           ; 8 frames of white
cl_wait:
        sys     FRAME
        dbnz    r4, cl_wait
        movi8   r4, 0           ; each full row, top first
cl_row: mov     r0, r4
        addi    r0, full_rows
        ldb     r6, [r0]
        mov     r1, r6          ; the board: rows above move down one
        movi8   r0, 0
        call    bidx
        addi    r2, W - 1       ; the last byte of row r6
        mov     r3, r2
        addi    r3, -W
cl_mv:  ldb     r0, [r3]
        stb     r0, [r2]
        dec     r2
        dec     r3
        cmpi    r2, board + W
        bcc     cl_mv
        movi    r2, board       ; row 0 empty
        movi8   r3, W
cl_z:   movi8   r0, 0
        stb     r0, [r2]
        inc     r2
        dbnz    r3, cl_z
        push    r4              ; the picture: the GPU moves the rows above down one cell
        mov     r3, r6
        addi    r3, -TOP
        movi8   r0, CELL
        mul     r3, r0
        cmpq    r3, 0
        beq     cl_top
        movi8   r0, BX
        movi8   r1, TOP * CELL - 12
        movi8   r2, W * CELL - 1
        movi8   r4, BX
        movi8   r5, TOP * CELL - 12 + CELL
        sys     BMP_COPY
cl_top: pop     r4
        movi8   r5, 0           ; and the top row from the board
cl_tr:  mov     r0, r5
        movi8   r1, TOP
        call    bidx
        ldb     r2, [r2]
        mov     r0, r5
        movi8   r1, TOP
        call    draw_cell
        inc     r5
        cmpi8   r5, W
        bcs     cl_tr
        inc     r4
        cmp     r4, r7
        bcc     cl_done
        jmp     cl_row
cl_done:
        mov     r0, r7
        pop     r4, r5, r6, r7
        ret

; add_score: r0 rows went: points (10, 30, 60, 100 times the level), level, sound, LED.
add_score:
        cmpq    r0, 0
        bne     as_go
        ret
as_go:  push    r4, r5
        mov     r5, r0
        lda     r1, [lines]
        add     r1, r0
        sta     r1, [lines]
        mov     r1, r0
        shlq    r1, 1
        addi    r1, points - 2
        ld      r0, [r1]
        lda     r1, [level]
        mul     r0, r1
        lda     r1, [score]
        add     r0, r1
        bcc     as_fit
        movi    r0, 0xFFFF
as_fit: sta     r0, [score]
        lda     r0, [lines]     ; level = 1 + lines / 10, up to 15
        movi8   r1, 10
        divu    r0, r1
        inc     r0
        cmpi8   r0, 15
        bls     as_lv
        movi8   r0, 15
as_lv:  lda     r1, [level]
        sta     r0, [level]
        cmp     r0, r1
        beq     as_snd
        movi8   r0, SFX_POWER   ; a new level
        movi8   r1, VOICE_B
        sys     SFX
        bra     as_led
as_snd: movi8   r0, SFX_COIN
        cmpq    r5, 4
        bne     as_sfx
        movi8   r0, SFX_POWER
as_sfx: movi8   r1, VOICE_B
        sys     SFX
as_led: mov     r1, r5          ; LED: one flash, the colour by rows
        dec     r1
        shlq    r1, 2
        addi    r1, led_rgb
        ldb     r2, [r1+1]
        ldb     r3, [r1+2]
        ldb     r1, [r1]
        movi8   r0, LED_FLASH
        movi    r4, 300
        movi8   r5, 0
        sys     LED
        call    draw_stats
        pop     r4, r5
        ret

; ---- input ----

; input: keys and the stick. In the demo a game key starts a game for the player.
input:  sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     in_held
        cmpi8   r1, KEY_ESCAPE
        bne     in_m
        jmp     quit
in_m:   cmpi8   r0, 'm'
        bne     in_act
        lda     r0, [music]
        xori    r0, 1
        sta     r0, [music]
        call    tune
        bra     input
in_act: call    action          ; r2 = what it is (0 none)
        cmpq    r2, 0
        beq     input
        lda     r0, [demo]
        cmpq    r0, 0
        beq     in_do
        movi8   r0, 0           ; the player takes over: a new game
        sta     r0, [demo]
        movi8   r0, 1
        sta     r0, [restart]
        movi8   r0, SFX_OK
        movi8   r1, VOICE_B
        sys     SFX
        ret
in_do:  call    do_action
        bra     input
in_held:
        lda     r0, [demo]
        cmpq    r0, 0
        beq     in_play
        sys     STICK           ; the demo: only a push of the stick
        cmpi    r0, 700
        bgt     in_take
        cmpi    r0, -700
        blt     in_take
        cmpq    r2, 0
        bne     in_take
        ret
in_take:
        movi8   r0, KEY_SPACE   ; as if a key was pressed
        movi8   r1, KEY_SPACE
        jmp     in_act
in_play:
        push    r4, r5
        sys     STICK
        mov     r4, r0          ; x
        mov     r5, r1          ; y
        lda     r0, [stick_btn] ; the button turns (once a press)
        sta     r2, [stick_btn]
        cmpq    r0, 0
        bne     ih_lr
        cmpq    r2, 0
        beq     ih_lr
        movi8   r0, 1
        call    try_turn
ih_lr:  movi8   r0, 0           ; down: falls faster
        cmpi    r5, -500
        bge     ih_dk
        movi8   r0, 1
ih_dk:  push    r0
        movi8   r0, KEY_DOWN
        sys     KEY_HELD
        pop     r1
        or      r0, r1
        push    r0
        movi8   r0, KEY_S
        sys     KEY_HELD
        pop     r1
        or      r0, r1
        sta     r0, [soft]
        movi8   r0, KEY_LEFT    ; left held
        movi8   r1, KEY_A
        mov     r2, r4
        neg     r2
        movi    r3, hold_l
        call    held
        cmpq    r0, 0
        beq     ih_r
        movi    r0, -1
        call    try_move
ih_r:   movi8   r0, KEY_RIGHT   ; right held
        movi8   r1, KEY_D
        mov     r2, r4
        movi    r3, hold_r
        call    held
        cmpq    r0, 0
        beq     ih_out
        movi8   r0, 1
        call    try_move
ih_out: pop     r4, r5
        ret

; held: keys r0 or r1 held, or the stick past 500 in this direction (r2), counted in the
; word at r3. r0 = 1 when it should move now: the stick when it gets there, then (keys and
; stick) every ARR frames after DAS. A key press moves by itself (do_action).
held:   push    r4, r5
        mov     r4, r3
        movi8   r5, 0           ; r5 = 1: the stick
        cmpi    r2, 500
        ble     he_keys
        movi8   r5, 1
        bra     he_on
he_keys:
        push    r1
        sys     KEY_HELD
        pop     r1
        cmpq    r0, 0
        bne     he_on
        mov     r0, r1
        sys     KEY_HELD
        cmpq    r0, 0
        bne     he_on
        movi8   r0, 0           ; let go
        st      r0, [r4]
        pop     r4, r5
        ret
he_on:  ld      r0, [r4]
        inc     r0
        st      r0, [r4]
        cmpq    r0, 1
        bne     he_rep
        mov     r0, r5          ; just pushed: the stick moves now
        pop     r4, r5
        ret
he_rep: cmpi8   r0, DAS
        bcs     he_no
        addi    r0, -DAS
        movi8   r1, ARR
        modu    r0, r1
        cmpq    r0, 0
        bne     he_no
        movi8   r0, 1
        pop     r4, r5
        ret
he_no:  movi8   r0, 0
        pop     r4, r5
        ret

; action: r2 = the game action of key (char r0, usage r1): 1 left, 2 right, 3 turn,
; 4 turn back, 5 down, 6 drop; 0 none.
action: movi8   r2, 1
        cmpi8   r1, KEY_LEFT
        beq     ac_out
        cmpi8   r0, 'a'
        beq     ac_out
        movi8   r2, 2
        cmpi8   r1, KEY_RIGHT
        beq     ac_out
        cmpi8   r0, 'd'
        beq     ac_out
        movi8   r2, 3
        cmpi8   r1, KEY_UP
        beq     ac_out
        cmpi8   r0, 'w'
        beq     ac_out
        cmpi8   r0, 'x'
        beq     ac_out
        movi8   r2, 4
        cmpi8   r0, 'z'
        beq     ac_out
        cmpi8   r0, 'q'
        beq     ac_out
        movi8   r2, 5
        cmpi8   r1, KEY_DOWN
        beq     ac_out
        cmpi8   r0, 's'
        beq     ac_out
        movi8   r2, 6
        cmpi8   r1, KEY_SPACE
        beq     ac_out
        cmpi8   r1, KEY_ENTER
        beq     ac_out
        movi8   r2, 0
ac_out: ret

; do_action: does action r2.
do_action:
        cmpq    r2, 1
        bne     da_2
        movi    r0, -1
        jmp     try_move
da_2:   cmpq    r2, 2
        bne     da_3
        movi8   r0, 1
        jmp     try_move
da_3:   cmpq    r2, 3
        bne     da_4
        movi8   r0, 1
        jmp     try_turn
da_4:   cmpq    r2, 4
        bne     da_5
        movi8   r0, 3
        jmp     try_turn
da_5:   cmpq    r2, 5
        bne     da_6
        jmp     try_down
da_6:   jmp     slam

; ---- the demo player ----

; ai_plan: tries every turn and column for the shape, rates each and picks the best.
ai_plan:
        push    r4, r5, r6, r7
        movi    r0, 0x8000
        sta     r0, [ai_best]
        lda     r0, [rot]
        sta     r0, [ai_rot]
        lda     r0, [px]
        sta     r0, [ai_px]
        movi8   r0, 0
        sta     r0, [tries]
        movi8   r6, 0           ; turn
ap_rot: movi    r7, -2          ; column
ap_col: mov     r0, r7
        lda     r1, [py]
        mov     r2, r6
        call    collide
        cmpq    r0, 0
        bne     ap_next
        lda     r5, [py]        ; as far down as it goes
ap_drop:
        mov     r0, r7
        mov     r1, r5
        inc     r1
        mov     r2, r6
        call    collide
        cmpq    r0, 0
        bne     ap_rate
        inc     r5
        bra     ap_drop
ap_rate:
        mov     r0, r7          ; put it there, rate the board, take it out
        mov     r1, r5
        mov     r2, r6
        movi8   r3, 1
        call    place
        call    rate
        mov     r4, r0
        mov     r0, r7
        mov     r1, r5
        mov     r2, r6
        movi8   r3, 0
        call    place
        lda     r0, [tries]
        inc     r0
        sta     r0, [tries]
        lda     r0, [ai_best]
        cmp     r4, r0
        ble     ap_next
        sta     r4, [ai_best]
        sta     r6, [ai_rot]
        sta     r7, [ai_px]
ap_next:
        inc     r7
        cmpi8   r7, W
        blt     ap_col
        inc     r6
        cmpq    r6, 4
        bcs     ap_rot
        movi8   r0, AI_PACE
        sta     r0, [ai_timer]
        call    draw_tries
        pop     r4, r5, r6, r7
        ret

; rate: r0 = how good the board is (signed): 38 x rows filled - 26 x height - 18 x holes -
; 9 x bumps. Full rows count as gone. Keeps r4-r7.
rate:   push    r4, r5, r6, r7
        movi8   r0, 0
        stba    r0, [nonfull + H]
        movi8   r7, 0           ; full rows
        movi8   r6, H - 1       ; row, bottom up
        movi    r4, board + (H - 1) * W
rt_row: movi8   r5, W
        mov     r3, r4
        movi8   r2, 1
rt_rc:  ldb     r0, [r3]
        cmpq    r0, 0
        bne     rt_rn
        movi8   r2, 0
        bra     rt_rd
rt_rn:  inc     r3
        dbnz    r5, rt_rc
rt_rd:  mov     r0, r6          ; rowfull[row], nonfull[row] = rows not full from here down
        addi    r0, rowfull
        stb     r2, [r0]
        add     r7, r2
        ldb     r1, [r0+H+1]
        xori    r2, 1
        add     r1, r2
        stb     r1, [r0+H]
        addi    r4, -W
        dec     r6
        bpl     rt_row
        sta     r7, [ev_lines]
        movi8   r0, 0
        sta     r0, [ev_agg]
        sta     r0, [ev_holes]
        sta     r0, [ev_bump]
        movi8   r6, 0           ; each column: its height and its holes
rt_col: movi    r4, board
        add     r4, r6
        movi    r3, rowfull
        movi8   r5, H
        movi8   r2, 0           ; height (0: no cell yet)
        movi8   r7, 0           ; holes
rt_cr:  ldb     r0, [r3]
        cmpq    r0, 0
        bne     rt_cn
        ldb     r0, [r4]
        cmpq    r2, 0
        bne     rt_below
        cmpq    r0, 0
        beq     rt_cn
        ldb     r2, [r3+H]
        bra     rt_cn
rt_below:
        cmpq    r0, 0
        bne     rt_cn
        inc     r7
rt_cn:  addi    r4, W
        inc     r3
        dbnz    r5, rt_cr
        lda     r0, [ev_agg]
        add     r0, r2
        sta     r0, [ev_agg]
        lda     r0, [ev_holes]
        add     r0, r7
        sta     r0, [ev_holes]
        cmpq    r6, 0
        beq     rt_first
        lda     r0, [ev_prev]
        sub     r0, r2
        bpl     rt_abs
        neg     r0
rt_abs: lda     r1, [ev_bump]
        add     r1, r0
        sta     r1, [ev_bump]
rt_first:
        sta     r2, [ev_prev]
        inc     r6
        cmpi8   r6, W
        bcs     rt_col
        lda     r0, [ev_lines]
        movi8   r1, 38
        mul     r0, r1
        lda     r2, [ev_agg]
        movi8   r1, 26
        mul     r2, r1
        sub     r0, r2
        lda     r2, [ev_holes]
        movi8   r1, 18
        mul     r2, r1
        sub     r0, r2
        lda     r2, [ev_bump]
        movi8   r1, 9
        mul     r2, r1
        sub     r0, r2
        pop     r4, r5, r6, r7
        ret

; ai_step: every AI_PACE frames one move towards the plan: turn, then sideways, then drop.
ai_step:
        lda     r0, [ai_timer]
        dec     r0
        sta     r0, [ai_timer]
        beq     as_move
        ret
as_move:
        movi8   r0, AI_PACE
        sta     r0, [ai_timer]
        lda     r0, [rot]
        lda     r1, [ai_rot]
        cmp     r0, r1
        beq     as_col
        movi8   r0, 1
        call    try_turn
        cmpq    r0, 0
        bne     as_drop
        ret
as_col: lda     r0, [px]
        lda     r1, [ai_px]
        cmp     r0, r1
        beq     as_drop
        movi8   r0, 1
        blt     as_side
        movi    r0, -1
as_side:
        call    try_move
        cmpq    r0, 0
        bne     as_drop
        ret
as_drop:
        jmp     slam

; ---- the panels ----

; draw_next: the next shape in its box.
draw_next:
        push    r4, r5, r6
        movi8   r0, NEXT_X - 5
        movi8   r1, NEXT_Y - 5
        movi8   r2, 54
        movi8   r3, 32
        movi8   r4, C_BG
        sys     BMP_FILL
        lda     r6, [kind]      ; shape_ptr reads [kind]
        lda     r0, [nkind]
        sta     r0, [kind]
        movi8   r2, 0
        call    shape_ptr
        sta     r6, [kind]
        mov     r6, r3
        movi8   r5, 4
dn_l:   ldb     r0, [r6]
        movi8   r1, CELL
        mul     r0, r1
        addi    r0, NEXT_X
        ldb     r1, [r6+1]
        movi8   r2, CELL
        mul     r1, r2
        addi    r1, NEXT_Y
        lda     r2, [nkind]
        call    draw_px
        addq    r6, 2
        dbnz    r5, dn_l
        pop     r4, r5, r6
        ret

; draw_panel: the words that don't change.
draw_panel:
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x000E
        sys     COLOR
        movi    r0, t_left
        movi8   r1, 0
        movi8   r2, 3
        call    lines_at
        movi    r0, 0x0009
        sys     COLOR
        movi    r0, t_help
        movi8   r1, 0
        movi8   r2, 17
        call    lines_at
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 30
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_next
        sys     PRINT
        lda     r0, [demo]
        cmpq    r0, 0
        beq     dp_player
        movi    r0, 0x0006
        sys     COLOR
        movi    r0, t_demo
        movi8   r1, 29
        movi8   r2, 9
        call    lines_at
        bra     dp_done
dp_player:
        movi    r0, 0x0003
        sys     COLOR
        movi8   r0, 29
        movi8   r1, 9
        sys     LOCATE
        movi    r0, t_player
        sys     PRINT
dp_done:
        jmp     hide

; lines_at: the lines of text at r0 (each ends with 0, an empty one ends the list) from
; column r1, row r2 down.
lines_at:
        push    r4, r5, r6
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
la_l:   ldb     r0, [r4]
        cmpq    r0, 0
        beq     la_out
        mov     r0, r5
        mov     r1, r6
        sys     LOCATE
        mov     r0, r4
        sys     PRINT
la_end: ldb     r0, [r4]
        inc     r4
        cmpq    r0, 0
        bne     la_end
        inc     r6
        bra     la_l
la_out: pop     r4, r5, r6
        ret

; draw_stats: score, best, rows and level.
draw_stats:
        movi    r0, 0x0001
        sys     COLOR
        lda     r0, [score]
        movi8   r1, 4
        call    num_at
        lda     r0, [best]
        movi8   r1, 7
        call    num_at
        lda     r0, [lines]
        movi8   r1, 10
        call    num_at
        lda     r0, [level]
        movi8   r1, 13
        call    num_at
        jmp     hide

; num_at: number r0 at column 1, row r1, with spaces after it.
num_at: push    r0
        movi8   r0, 1
        sys     LOCATE
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        ret

; draw_tries: how many places the demo rated for this shape.
draw_tries:
        movi    r0, 0x000D
        sys     COLOR
        movi8   r0, 29
        movi8   r1, 12
        sys     LOCATE
        lda     r0, [tries]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_tries
        sys     PRINT
        jmp     hide

; hide: no text cursor (see stars.s).
hide:   push    r0, r1, r2
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r0, r1, r2
        ret

; ---- game over ----

; game_over: the well fills with grey from below, the best score is saved if beaten, a pause
; (a key ends it; in the demo a key starts a game).
game_over:
        push    r4, r5, r6
        movi8   r0, SFX_HIT
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, 1
        sys     STOP
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 0
        movi8   r3, 0
        movi    r4, 600
        movi8   r5, 0
        sys     LED
        movi8   r6, H - 1
go_fill:
        movi8   r5, 0
go_fc:  mov     r0, r5
        mov     r1, r6
        movi8   r2, V_DEAD
        call    draw_cell
        inc     r5
        cmpi8   r5, W
        bcs     go_fc
        mov     r0, r6
        andi    r0, 1
        beq     go_fn
        sys     FRAME
go_fn:  dec     r6
        cmpq    r6, TOP
        bcc     go_fill
        movi8   r0, 15
        movi8   r1, 12
        sys     LOCATE
        movi    r0, 0x1002
        sys     COLOR
        movi    r0, t_over
        sys     PRINT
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
        movi8   r0, 14
        movi8   r1, 14
        sys     LOCATE
        movi    r0, 0x1005
        sys     COLOR
        movi    r0, t_newbest
        sys     PRINT
        movi8   r0, SFX_OK
        movi8   r1, VOICE_B
        sys     SFX
go_wait:
        call    hide
        movi8   r4, 180         ; 3 s, or a key after the first second
go_loop:
        sys     FRAME
        sys     KEY_GET
        cmpq    r1, 0
        beq     go_next
        cmpi8   r1, KEY_ESCAPE
        beq     go_quit
        cmpi8   r4, 120
        bcc     go_next
        movi8   r0, 0           ; a key: the player plays the next game
        sta     r0, [demo]
        bra     go_done
go_next:
        dbnz    r4, go_loop
go_done:
        pop     r4, r5, r6
        ret
go_quit:
        jmp     quit

; ---- data ----

kind:       .word 0
nkind:      .word 0
rot:        .word 0
px:         .word 0
py:         .word 0
gtimer:     .word 0
ground:     .word 0
soft:       .word 0
pending:    .word 0
dirty:      .word 0
drawn_ok:   .word 0
hold_l:     .word 0
hold_r:     .word 0
stick_btn:  .word 0
score:      .word 0
best:       .word 0
lines:      .word 0
level:      .word 1
demo:       .word 1
restart:    .word 0
music:      .word 1
tries:      .word 0
ai_best:    .word 0
ai_rot:     .word 0
ai_px:      .word 0
ai_timer:   .word 0
ev_lines:   .word 0
ev_agg:     .word 0
ev_holes:   .word 0
ev_bump:    .word 0
ev_prev:    .word 0
bag_pos:    .word 0
bag:        .zero 8
drawn:      .zero 16            ; the cells drawn: the shape, then the ghost
full_rows:  .zero 4

points:     .word 10, 30, 60, 100
speeds:     .byte 40, 34, 29, 25, 21, 18, 15, 12, 10, 8, 6, 5, 4, 3, 2
kicks:      .byte 0, 0xFF, 1, 0xFE, 2, 0x80
led_rgb:    .byte 0, 160, 255, 0, 0, 255, 120, 0, 255, 0, 255, 0, 255, 200, 0, 0

t_title:    .asciz "BLOCKS"
t_left:     .asciz "SCORE"
            .asciz " "
            .asciz " "
            .asciz "BEST"
            .asciz " "
            .asciz " "
            .asciz "ROWS"
            .asciz " "
            .asciz " "
            .asciz "LEVEL"
            .byte 0
t_help:     .asciz "<- ->  move"
            .asciz "Up    turn"
            .asciz "Down  fall"
            .asciz "Space drop"
            .asciz "M    music"
            .asciz "Esc   quit"
            .byte 0
t_next:     .asciz "NEXT"
t_demo:     .asciz "DEMO: the"
            .asciz "CPU plays."
            .asciz " "
            .asciz " "
            .asciz "places it"
            .asciz "rated for"
            .asciz "the shape"
            .asciz " "
            .asciz "Press a key"
            .asciz "to play!"
            .byte 0
t_player:   .asciz "YOUR GAME"
t_tries:    .asciz "   "
t_pad:      .asciz "    "
t_over:     .asciz "GAME OVER"
t_newbest:  .asciz "NEW BEST!"

; Colours: the backdrop; 64 well, 65 grid, 66 ghost, 67 frame, 68 white, 69 spare, then for
; each shape main, light, dark (orange, teal, violet, lime, rose, gold, sky blue).
pal0:   .word   0x0042
pal64:  .word   0x10A5, 0x2148, 0x6BD4, 0x5B32, 0xFFFF, 0x0000, 0xF465, 0xF5F1
        .word   0x7A22, 0x1DF5, 0x86DA, 0x0AEA, 0x929B, 0xC4FD, 0x494D, 0x8E86
        .word   0xBF31, 0x4343, 0xE22D, 0xF4D5, 0x7106, 0xF646, 0xF711, 0x7B23
        .word   0x44BE, 0x9E3E, 0x224F

; The seven shapes, four turns each: four cells (dx, dy) in a 4 x 4 (bar, square) or 3 x 3 box.
shapes:
        .byte   0, 1, 1, 1, 2, 1, 3, 1      ; bar
        .byte   2, 0, 2, 1, 2, 2, 2, 3
        .byte   3, 2, 2, 2, 1, 2, 0, 2
        .byte   1, 3, 1, 2, 1, 1, 1, 0
        .byte   1, 0, 2, 0, 1, 1, 2, 1      ; square (the same every turn)
        .byte   1, 0, 2, 0, 1, 1, 2, 1
        .byte   1, 0, 2, 0, 1, 1, 2, 1
        .byte   1, 0, 2, 0, 1, 1, 2, 1
        .byte   1, 0, 0, 1, 1, 1, 2, 1      ; T
        .byte   2, 1, 1, 0, 1, 1, 1, 2
        .byte   1, 2, 2, 1, 1, 1, 0, 1
        .byte   0, 1, 1, 2, 1, 1, 1, 0
        .byte   1, 0, 2, 0, 0, 1, 1, 1      ; S
        .byte   2, 1, 2, 2, 1, 0, 1, 1
        .byte   1, 2, 0, 2, 2, 1, 1, 1
        .byte   0, 1, 0, 0, 1, 2, 1, 1
        .byte   0, 0, 1, 0, 1, 1, 2, 1      ; Z
        .byte   2, 0, 2, 1, 1, 1, 1, 2
        .byte   2, 2, 1, 2, 1, 1, 0, 1
        .byte   0, 2, 0, 1, 1, 1, 1, 0
        .byte   0, 0, 0, 1, 1, 1, 2, 1      ; J
        .byte   2, 0, 1, 0, 1, 1, 1, 2
        .byte   2, 2, 2, 1, 1, 1, 0, 1
        .byte   0, 2, 1, 2, 1, 1, 1, 0
        .byte   2, 0, 0, 1, 1, 1, 2, 1      ; L
        .byte   2, 2, 1, 0, 1, 1, 1, 2
        .byte   0, 2, 2, 1, 1, 1, 0, 1
        .byte   0, 0, 1, 2, 1, 1, 1, 0

; The music: an original tune in A minor, (note, ticks of 125 ms).
melody:
        .byte   69, 2, 72, 1, 76, 1, 74, 2, 72, 1, 71, 1
        .byte   69, 2, 64, 2, 69, 2, 72, 2
        .byte   71, 2, 67, 1, 71, 1, 74, 2, 71, 2
        .byte   72, 2, 69, 2, 69, 4
        .byte   77, 2, 76, 1, 74, 1, 72, 2, 74, 2
        .byte   76, 2, 72, 2, 69, 4
        .byte   67, 2, 69, 1, 71, 1, 72, 2, 76, 2
        .byte   74, 2, 71, 2, 69, 2, 0, 2
        .byte   64, 1, 69, 1, 72, 1, 76, 1, 81, 2, 76, 2
        .byte   77, 1, 76, 1, 74, 1, 72, 1, 74, 4
        .byte   71, 1, 74, 1, 77, 1, 74, 1, 71, 2, 67, 2
        .byte   69, 2, 72, 2, 69, 4
MELODY_N = ($ - melody) // 2

rowfull:    .zero H
nonfull:    .zero H + 1
board:      .zero W * H
