; MAZE3D: find the gem in a hedge maze, walking in it in 3D. Every round is a new maze
; (15 x 15 blocks, made with a random depth-first walk), which the program turns into one
; mesh of wall faces itself: only the faces next to a path, about 300 quads. Up / down walk,
; left / right turn (arrows, W A S D or the stick); M shows or hides the map. The best time
; is kept in the save area. Nobody playing: it walks by itself, keeping its right hand on
; the hedge (that finds the way out of any maze like this one). Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/maze3d.s
;   build-sim/hzsim tools/vm-examples/maze3d.hzp

        .title  "MAZE3D"

N          = 15             ; blocks a side (odd: rooms at odd rows and columns)
BLOCK      = 64             ; world units a block
WALL_H     = 72
EYE        = 40
FINE        = 16             ; positions are kept in 1/16 units
RADIUS     = 14 * FINE       ; how close to a hedge
SPEED      = 48             ; 3 units a frame
TURN       = 900            ; binary angle a frame
GOAL       = N - 2          ; the gem's block: row and column 13
MAP_COL    = 25             ; the map: text columns 25..39, rows 2..16
MAP_ROW    = 2
LAYERS_TEXT_3D = 0x18
VISIBLE    = 0x80
FLAT       = 0
TEXTURE    = 2
REC        = 17
O_X        = 3
O_Y        = 5
O_Z        = 7
O_YAW      = 9
M_MAZE     = 0
M_FLOOR    = 1
M_GEM      = 2
BLOCK_CHAR = 0x8B           ; a full block in the font
KEY_ESCAPE = 0x29
KEY_TAB    = 0x2B
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_DOWN   = 0x51
KEY_UP     = 0x52
KEY_W      = 0x1A
KEY_A      = 0x04
KEY_S      = 0x16
KEY_D      = 0x07
SFX_OK     = 3
SFX_POWER  = 7

start:  sys     GFX_INIT
        movi8   r0, 0           ; the sky
        movi    r1, sky
        movi8   r2, 1
        sys     PALETTE
        movi8   r0, 64          ; ramps 64..127
        movi    r1, ramps
        movi8   r2, 64
        sys     PALETTE
        movi    r0, 193         ; the floor's colours
        movi    r1, floor_colours
        movi8   r2, 2
        sys     PALETTE
        movi8   r0, 1
        movi    r1, floor_pattern
        sys     PATTERN_LOAD
        movi8   r0, LAYERS_TEXT_3D
        sys     LAYERS
        movi8   r0, 0           ; the best time, tenths of a second (none: 0)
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
        sta     r0, [map_on]

round:  call    hud
        movi    r0, making_text
        sys     PRINT
        call    hide
        sys     FRAME
        call    make_maze
        call    build_mesh
        call    load_scene
        call    hud
        call    draw_map
        movi    r0, (BLOCK + BLOCK // 2) * FINE   ; the start: block (1, 1), looking along +z
        sta     r0, [px]
        sta     r0, [pz]
        movi8   r0, 0
        sta     r0, [yaw]
        movi8   r0, 1
        sta     r0, [cell_r]
        sta     r0, [cell_c]
        movi8   r0, 0           ; the walker: facing +z, deciding at once
        sta     r0, [dir]
        call    choose_way
        lda     r0, [dir]       ; everyone starts looking down the open path
        movi8   r1, 14
        shl     r0, r1
        sta     r0, [yaw]
        movi    r0, 0xFFFF      ; the map marker is drawn on the first frame
        sta     r0, [marker]
        sys     TIME_MS
        sta     r0, [t0]
        sta     r1, [t0+2]

loop:   call    input
        lda     r0, [demo]
        cmpq    r0, 0
        beq     l_player
        call    walker
        bra     l_view
l_player:
        call    player
l_view: lda     r0, [gem_obj+O_YAW]
        addi    r0, 900
        sta     r0, [gem_obj+O_YAW]
        movi    r0, gem_obj
        sys     G3D_OBJECT
        lda     r0, [px]
        sarq    r0, 4
        sta     r0, [camera]
        lda     r0, [pz]
        sarq    r0, 4
        sta     r0, [camera+4]
        lda     r0, [yaw]
        sta     r0, [camera+6]
        movi    r0, camera
        sys     G3D_CAMERA
        call    marker_move
        lda     r0, [tick]
        inc     r0
        sta     r0, [tick]
        andi    r0, 7
        bne     l_goal
        call    show_time
l_goal: call    at_goal
        cmpq    r0, 0
        bne     won
        sys     FRAME
        jmp     loop

won:    call    found
        jmp     round

quit:   movi8   r0, 0
        sys     EXIT

; ---- the maze ----

; make_maze: grid = all hedge, then a random depth-first walk carves the paths from (1, 1).
make_maze:
        push    r4, r5, r6, r7
        movi    r4, grid
        movi8   r5, N * N
mm_fill:
        movi8   r0, 1
        stb     r0, [r4]
        inc     r4
        dbnz    r5, mm_fill
        movi8   r0, N + 1       ; block (1, 1)
        movi    r1, grid
        add     r1, r0
        movi8   r2, 0
        stb     r2, [r1]
        movi    r7, stack       ; r7 = the stack's top (bytes: block numbers)
        stb     r0, [r7]
        inc     r7
mm_step:
        movi    r0, stack
        cmp     r7, r0
        bne     mm_more
        pop     r4, r5, r6, r7
        ret
mm_more:
        ldb     r4, [r7-1]      ; r4 = the block on top
        mov     r0, r4          ; r5 = its row, r6 = its column
        movi8   r1, N
        divu    r0, r1
        mov     r5, r0
        mov     r0, r4
        modu    r0, r1
        mov     r6, r0
        movi8   r3, 0           ; how many ways: their deltas go to ways
        cmpi8   r5, N - 3       ; +z: row + 2 inside?
        bcc     mm_w1
        movi8   r0, N
        call    mm_try
mm_w1:  cmpi8   r6, N - 3       ; +x
        bcc     mm_w2
        movi8   r0, 1
        call    mm_try
mm_w2:  cmpi8   r5, 3           ; -z
        bcs     mm_w3
        movi    r0, -N
        call    mm_try
mm_w3:  cmpi8   r6, 3           ; -x
        bcs     mm_w4
        movi    r0, -1
        call    mm_try
mm_w4:  cmpq    r3, 0
        bne     mm_go
        dec     r7              ; a dead end: back one
        jmp     mm_step
mm_go:  sys     RANDOM
        modu    r0, r3
        shlq    r0, 1
        addi    r0, ways
        ld      r0, [r0]        ; the delta
        movi    r1, grid        ; carve the block between and the next one
        add     r1, r4
        add     r1, r0
        movi8   r2, 0
        stb     r2, [r1]
        add     r1, r0
        stb     r2, [r1]
        add     r0, r4          ; push the next one
        add     r0, r0
        sub     r0, r4
        stb     r0, [r7]
        inc     r7
        jmp     mm_step

; mm_try: the block two steps away by delta r0 from r4 still hedge: one more way (r3).
mm_try: mov     r1, r0
        add     r1, r1
        add     r1, r4
        addi    r1, grid
        ldb     r1, [r1]
        cmpq    r1, 0
        beq     mt_out
        mov     r1, r3
        shlq    r1, 1
        addi    r1, ways
        st      r0, [r1]
        inc     r3
mt_out: ret

; solid_rc: r0 = 1 if block (row r0, column r1) is hedge (outside counts as hedge).
solid_rc:
        cmpi8   r0, N
        bcc     sr_out
        cmpi8   r1, N
        bcc     sr_out
        movi8   r2, N
        mul     r0, r2
        add     r0, r1
        addi    r0, grid
        ldb     r0, [r0]
        ret
sr_out: movi8   r0, 1
        ret

; build_mesh: a quad on every hedge face that has a path in front of it.
build_mesh:
        push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [nv]
        sta     r0, [nt]
        movi    r0, verts
        sta     r0, [vp]
        movi    r0, tris
        sta     r0, [tp]
        movi8   r4, 0           ; row
bm_row: movi8   r5, 0           ; column
bm_col: mov     r0, r4
        mov     r1, r5
        call    solid_rc
        cmpq    r0, 0
        beq     bm_next
        movi8   r6, 0           ; each side
bm_side:
        mov     r0, r6
        shlq    r0, 1
        mov     r1, r0
        addi    r0, drs
        ld      r0, [r0]
        add     r0, r4
        addi    r1, dcs
        ld      r1, [r1]
        add     r1, r5
        call    solid_rc
        cmpq    r0, 0
        bne     bm_noface
        call    face            ; r4 row, r5 column, r6 side
bm_noface:
        inc     r6
        cmpq    r6, 4
        bcs     bm_side
bm_next:
        inc     r5
        cmpi8   r5, N
        bcs     bm_col
        inc     r4
        cmpi8   r4, N
        bcs     bm_row
        pop     r4, r5, r6, r7
        ret

; face: the quad on side r6 of block (r4, r5): 4 vertices, 2 triangles (clockwise from the
; front). The corners come from face_corners: for each, x, y and z: 0 low, 1 high.
face:   push    r4, r5, r6, r7
        mov     r7, r6          ; r7 -> this side's 12 corner bytes
        shlq    r7, 2
        mov     r0, r7
        shlq    r7, 1
        add     r7, r0
        addi    r7, face_corners
        lda     r3, [vp]
        movi8   r2, 4
fa_corner:
        push    r2
        ldb     r0, [r7]        ; x = column x 64 (+ 64)
        mov     r1, r5
        add     r1, r0
        shlq    r1, 6
        st      r1, [r3]
        ldb     r0, [r7+1]      ; y = 0 or WALL_H
        movi8   r1, WALL_H
        mul     r1, r0
        st      r1, [r3+2]
        ldb     r0, [r7+2]      ; z = row x 64 (+ 64)
        mov     r1, r4
        add     r1, r0
        shlq    r1, 6
        st      r1, [r3+4]
        mov     r0, r6          ; the side's normal
        mov     r1, r0
        shlq    r0, 1
        add     r0, r1
        addi    r0, normals
        ldb     r1, [r0]
        stb     r1, [r3+6]
        ldb     r1, [r0+1]
        stb     r1, [r3+7]
        ldb     r1, [r0+2]
        stb     r1, [r3+8]
        addq    r3, 7
        addq    r3, 2
        addq    r7, 3
        pop     r2
        dbnz    r2, fa_corner
        sta     r3, [vp]
        lda     r0, [nv]        ; triangles (v, v+1, v+2) and (v, v+2, v+3)
        lda     r3, [tp]
        mov     r1, r4          ; two hedge greens, mixed
        add     r1, r5
        add     r1, r6
        andi    r1, 1
        shlq    r1, 2           ; material 0 or 4
        st      r0, [r3]
        inc     r0
        st      r0, [r3+2]
        inc     r0
        st      r0, [r3+4]
        stb     r1, [r3+6]
        addi    r3, 13
        addq    r0, -2
        st      r0, [r3]
        addq    r0, 2
        st      r0, [r3+2]
        inc     r0
        st      r0, [r3+4]
        stb     r1, [r3+6]
        addi    r3, 13
        sta     r3, [tp]
        inc     r0
        sta     r0, [nv]
        lda     r0, [nt]
        addq    r0, 2
        sta     r0, [nt]
        pop     r4, r5, r6, r7
        ret

; load_scene: a clean 3D layer: materials, the three meshes, the three objects.
load_scene:
        push    r4, r5
        sys     G3D_RESET
        movi    r4, materials
        movi8   r5, 5
ls_mat: ldb     r0, [r4]
        ldb     r1, [r4+1]
        ldb     r2, [r4+2]
        ldb     r3, [r4+3]
        push    r4, r5
        ldb     r5, [r4+5]
        ldb     r4, [r4+4]
        sys     G3D_MATERIAL
        pop     r4, r5
        addi    r4, 6
        dbnz    r5, ls_mat
        lda     r0, [nv]        ; the maze's counts into the mesh table
        sta     r0, [meshes+2]
        lda     r0, [nt]
        sta     r0, [meshes+4]
        movi    r4, meshes
        movi8   r5, 3
ls_mesh:
        ld      r0, [r4]
        ld      r1, [r4+2]
        ld      r2, [r4+4]
        sys     G3D_MESH
        cmpq    r0, 0
        bne     ls_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+6]
        ld      r3, [r4+2]
        sys     G3D_VERTS
        cmpq    r0, 0
        bne     ls_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+8]
        ld      r3, [r4+4]
        sys     G3D_TRIS
        cmpq    r0, 0
        bne     ls_fail
        addi    r4, 10
        dbnz    r5, ls_mesh
        movi    r0, maze_obj
        sys     G3D_OBJECT
        movi    r0, floor_obj
        sys     G3D_OBJECT
        movi    r0, gem_obj
        sys     G3D_OBJECT
        pop     r4, r5
        ret
ls_fail:
        push    r0
        movi    r0, failed
        sys     PRINT
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, 1
        sys     EXIT

; ---- moving ----

; input: Esc, M; any key or the stick ends the demo. A key press also walks or turns for a
; moment (8 frames), for keyboards that can't hold keys.
input:  sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     in_stick
        cmpi8   r1, KEY_ESCAPE
        bne     in_key
        jmp     quit
in_key: ori     r0, 0x20
        cmpi8   r0, 'm'
        beq     in_map
        cmpi8   r1, KEY_TAB
        beq     in_map
        call    take_over
        movi8   r2, 8
        cmpi8   r1, KEY_UP
        beq     in_fwd
        cmpi8   r1, KEY_W
        beq     in_fwd
        cmpi8   r1, KEY_DOWN
        beq     in_back
        cmpi8   r1, KEY_S
        beq     in_back
        cmpi8   r1, KEY_LEFT
        beq     in_left
        cmpi8   r1, KEY_A
        beq     in_left
        cmpi8   r1, KEY_RIGHT
        beq     in_right
        cmpi8   r1, KEY_D
        beq     in_right
        bra     input
in_fwd: sta     r2, [t_fwd]
        bra     input
in_back:
        sta     r2, [t_back]
        bra     input
in_left:
        sta     r2, [t_left]
        bra     input
in_right:
        sta     r2, [t_right]
        bra     input
in_map: lda     r0, [map_on]
        xori    r0, 1
        sta     r0, [map_on]
        call    draw_map
        movi    r0, 0xFFFF
        sta     r0, [marker]
        bra     input
in_stick:
        sys     STICK
        mov     r2, r0
        cmpq    r2, 0
        bge     in_sx
        neg     r2
in_sx:  cmpi    r2, 250
        bhi     in_took
        mov     r2, r1
        cmpq    r2, 0
        bge     in_sy
        neg     r2
in_sy:  cmpi    r2, 250
        bls     in_out
in_took:
        call    take_over
in_out: ret

; take_over: the demo ends; the player walks from where it is.
take_over:
        push    r0, r1, r2
        lda     r0, [demo]
        cmpq    r0, 0
        beq     to_out
        movi8   r0, 0
        sta     r0, [demo]
        call    hud
        movi    r0, 0xFFFF
        sta     r0, [marker]
to_out: pop     r0, r1, r2
        ret

; held: r0 = 1 if key r0 or key r1 is held, or the timer at r2 still runs (it counts down).
held:   push    r1
        sys     KEY_HELD
        pop     r1
        cmpq    r0, 0
        bne     hd_yes
        mov     r0, r1
        sys     KEY_HELD
        cmpq    r0, 0
        bne     hd_yes
        ld      r0, [r2]
        cmpq    r0, 0
        beq     hd_out
        dec     r0
        st      r0, [r2]
hd_yes: movi8   r0, 1
hd_out: ret

; player: turn and walk from the keys and the stick.
player: push    r4, r5
        movi8   r4, 0           ; r4 = turn, r5 = walk
        movi8   r5, 0
        movi8   r0, KEY_LEFT
        movi8   r1, KEY_A
        movi    r2, t_left
        call    held
        cmpq    r0, 0
        beq     pl_r
        addi    r4, -TURN
pl_r:   movi8   r0, KEY_RIGHT
        movi8   r1, KEY_D
        movi    r2, t_right
        call    held
        cmpq    r0, 0
        beq     pl_f
        addi    r4, TURN
pl_f:   movi8   r0, KEY_UP
        movi8   r1, KEY_W
        movi    r2, t_fwd
        call    held
        cmpq    r0, 0
        beq     pl_b
        addi    r5, SPEED
pl_b:   movi8   r0, KEY_DOWN
        movi8   r1, KEY_S
        movi    r2, t_back
        call    held
        cmpq    r0, 0
        beq     pl_stick
        addi    r5, -SPEED
pl_stick:
        sys     STICK           ; x turns (up to TURN), y walks (up to SPEED)
        push    r1
        movi8   r1, 9
        mul     r0, r1
        movi8   r1, 10
        divs    r0, r1          ; x * 0.9
        add     r4, r0
        pop     r0
        movi8   r1, 48
        mul     r0, r1
        movi    r1, 1000
        divs    r0, r1
        add     r5, r0
        lda     r0, [yaw]
        add     r0, r4
        sta     r0, [yaw]
        cmpq    r5, 0
        beq     pl_out
        sys     SINCOS          ; step = (sin, cos) / 256 x walk / 64
        sarq    r0, 8
        mul     r0, r5
        sarq    r0, 6
        sarq    r1, 8
        mul     r1, r5
        sarq    r1, 6
        push    r1
        call    try_x
        pop     r0
        call    try_z
pl_out: pop     r4, r5
        ret

; try_x / try_z: move by r0 along x / z unless a hedge is in the way.
try_x:  lda     r1, [px]
        add     r0, r1
        push    r0
        lda     r1, [pz]
        call    blocked
        pop     r1
        cmpq    r0, 0
        bne     tr_out
        sta     r1, [px]
tr_out: ret
try_z:  lda     r1, [pz]
        add     r1, r0
        push    r1
        lda     r0, [px]
        call    blocked
        pop     r1
        cmpq    r0, 0
        bne     tr_out
        sta     r1, [pz]
        ret

; blocked: r0 = 1 if a circle of RADIUS at (x r0, z r1) (1/16 units) touches a hedge.
blocked:
        push    r4, r5, r6
        mov     r4, r0
        mov     r5, r1
        movi8   r6, 4           ; the four corners of the square round it
bl_corner:
        mov     r0, r6
        andi    r0, 1
        movi    r2, -RADIUS
        cmpq    r0, 0
        beq     bl_x
        movi    r2, RADIUS
bl_x:   add     r2, r4
        mov     r0, r6
        andi    r0, 2
        movi    r3, -RADIUS
        cmpq    r0, 0
        beq     bl_z
        movi    r3, RADIUS
bl_z:   add     r3, r5
        mov     r0, r3          ; row = z / 1024, column = x / 1024
        shrq    r0, 10
        mov     r1, r2
        shrq    r1, 10
        call    solid_rc
        cmpq    r0, 0
        bne     bl_out
        dbnz    r6, bl_corner
bl_out: pop     r4, r5, r6
        ret

; walker: the demo. It turns to its way, walks to the middle of the next block, and there
; chooses again (choose_way).
walker: push    r4, r5
        lda     r0, [dir]       ; turn first: yaw towards dir x 90 degrees
        movi8   r1, 14
        shl     r0, r1
        lda     r1, [yaw]
        sub     r0, r1          ; the signed difference
        mov     r2, r0
        cmpq    r2, 0
        bge     wk_abs
        neg     r2
wk_abs: cmpi    r2, 1400
        bls     wk_aligned
        cmpq    r0, 0
        blt     wk_left
        addi    r1, 1400
        bra     wk_turned
wk_left:
        addi    r1, -1400
wk_turned:
        sta     r1, [yaw]
        jmp     wk_out
wk_aligned:
        add     r1, r0
        sta     r1, [yaw]
        lda     r4, [dir]       ; walk along the way
        shlq    r4, 1
        mov     r5, r4
        addi    r4, dcs
        ld      r4, [r4]        ; dx
        addi    r5, drs
        ld      r5, [r5]        ; dz
        movi8   r0, SPEED
        mul     r4, r0
        mul     r5, r0
        lda     r0, [px]
        add     r0, r4
        sta     r0, [px]
        lda     r0, [pz]
        add     r0, r5
        sta     r0, [pz]
        lda     r0, [cell_c]    ; there yet? |middle of the target - position| < SPEED
        shlq    r0, 10
        addi    r0, BLOCK // 2 * FINE
        lda     r1, [px]
        sub     r0, r1
        bpl     wk_dx
        neg     r0
wk_dx:  cmpi8   r0, SPEED
        bcc     wk_out
        lda     r0, [cell_r]
        shlq    r0, 10
        addi    r0, BLOCK // 2 * FINE
        lda     r1, [pz]
        sub     r0, r1
        bpl     wk_dz
        neg     r0
wk_dz:  cmpi8   r0, SPEED
        bcc     wk_out
        lda     r0, [cell_c]    ; arrived: exactly in the middle, choose again
        shlq    r0, 10
        addi    r0, BLOCK // 2 * FINE
        sta     r0, [px]
        lda     r0, [cell_r]
        shlq    r0, 10
        addi    r0, BLOCK // 2 * FINE
        sta     r0, [pz]
        call    choose_way
wk_out: pop     r4, r5
        ret

; choose_way: right hand on the hedge: try right, ahead, left, back; the first free way
; becomes dir and its block the target (cell_r, cell_c).
choose_way:
        push    r4, r5
        movi    r4, hand_order
        movi8   r5, 4
cw_try: lda     r0, [dir]
        ldb     r1, [r4]
        add     r0, r1
        andi    r0, 3
        push    r0
        shlq    r0, 1
        mov     r1, r0
        addi    r0, drs
        ld      r0, [r0]
        lda     r2, [cell_r]
        add     r0, r2
        addi    r1, dcs
        ld      r1, [r1]
        lda     r2, [cell_c]
        add     r1, r2
        push    r0, r1
        call    solid_rc
        mov     r2, r0
        pop     r0, r1
        cmpq    r2, 0
        beq     cw_found
        pop     r0
        inc     r4
        dbnz    r5, cw_try
        pop     r4, r5
        ret
cw_found:
        sta     r0, [cell_r]
        sta     r1, [cell_c]
        pop     r0
        sta     r0, [dir]
        pop     r4, r5
        ret

; at_goal: r0 = 1 if within 24 units of the gem.
at_goal:
        lda     r0, [px]
        movi    r1, (GOAL * BLOCK + BLOCK // 2) * FINE
        sub     r0, r1
        bpl     ag_x
        neg     r0
ag_x:   cmpi    r0, 24 * FINE
        bcc     ag_no
        lda     r0, [pz]
        sub     r0, r1
        bpl     ag_z
        neg     r0
ag_z:   cmpi    r0, 24 * FINE
        bcc     ag_no
        movi8   r0, 1
        ret
ag_no:  movi8   r0, 0
        ret

; found: the time, saved if it's the best (not in the demo), a sound, 3 s.
found:  push    r4, r5
        movi8   r0, SFX_POWER
        movi8   r1, 1
        sys     SFX
        call    elapsed
        mov     r4, r0
        movi8   r0, 10
        movi8   r1, 12
        sys     LOCATE
        movi    r0, 0x1005
        sys     COLOR
        movi    r0, found_text
        sys     PRINT
        mov     r0, r4
        call    print_tenths
        movi    r0, sec_text
        sys     PRINT
        call    hide
        lda     r0, [demo]
        cmpq    r0, 0
        bne     fd_wait
        lda     r0, [best]
        cmpq    r0, 0
        beq     fd_new
        cmp     r4, r0
        bcc     fd_wait
fd_new: sta     r4, [best]
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_WRITE
        movi8   r0, 14
        movi8   r1, 14
        sys     LOCATE
        movi    r0, 0x1003
        sys     COLOR
        movi    r0, best_text
        sys     PRINT
        call    hide
        movi8   r0, SFX_OK
        movi8   r1, 0
        sys     SFX
fd_wait:
        movi8   r5, 180
fd_loop:
        lda     r0, [gem_obj+O_YAW]
        addi    r0, 3000
        sta     r0, [gem_obj+O_YAW]
        movi    r0, gem_obj
        sys     G3D_OBJECT
        sys     FRAME
        sys     KEY_GET
        cmpi8   r1, KEY_ESCAPE
        bne     fd_next
        jmp     quit
fd_next:
        dbnz    r5, fd_loop
        pop     r4, r5
        ret

; elapsed: r0 = tenths of a second since the round began (at most 6553.5 s).
elapsed:
        sys     TIME_MS
        lda     r2, [t0]
        lda     r3, [t0+2]
        sub     r0, r2
        sbc     r1, r3
        movi    r2, 100
        cmpi    r1, 100         ; past 6553 s: the most
        bcc     el_max
        cmpq    r1, 0           ; 32 / 16 division: high word first
        beq     el_div
        push    r4
        mov     r4, r1          ; (high x 65536 + low) / 100 with high < 100:
        movi    r3, 655         ; 65536 / 100 = 655 r 36
        mul     r4, r3
        push    r4
        mov     r4, r1
        movi8   r3, 36
        mul     r4, r3          ; high x 36 < 3600
        movi    r3, 100
        divu    r0, r3          ; low / 100
        add     r0, r4          ; (an estimate good to a few tenths)
        pop     r4
        add     r0, r4
        pop     r4
        ret
el_div: divu    r0, r2
        ret
el_max: movi    r0, 65535
        ret

; print_tenths: r0 tenths as "12.3".
print_tenths:
        push    r4
        mov     r4, r0
        movi8   r1, 10
        divu    r0, r1
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, '.'
        sys     PUTC
        mov     r0, r4
        movi8   r1, 10
        modu    r0, r1
        movi8   r1, 0
        sys     PRINT_NUM
        pop     r4
        ret

; ---- the screen's text ----

hud:    movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        movi8   r0, 26
        movi8   r1, 0
        sys     LOCATE
        movi    r0, best_label
        sys     PRINT
        lda     r0, [best]
        cmpq    r0, 0
        beq     hud_none
        call    print_tenths
        bra     hud_row1
hud_none:
        movi    r0, none_text
        sys     PRINT
hud_row1:
        movi8   r0, 0
        movi8   r1, 1
        sys     LOCATE
        movi    r0, 0x0001
        sys     COLOR
        movi    r0, help_text
        lda     r1, [demo]
        cmpq    r1, 0
        beq     hud_help
        movi    r0, 0x000D
        sys     COLOR
        movi    r0, demo_text
hud_help:
        sys     PRINT
        call    hide
        ret

show_time:
        movi8   r0, 14
        movi8   r1, 0
        sys     LOCATE
        movi    r0, 0x0001
        sys     COLOR
        call    elapsed
        call    print_tenths
        movi    r0, sec_text
        sys     PRINT
        call    hide
        ret

; draw_map: the maze in the corner (or the corner cleared): hedge = a green block.
draw_map:
        push    r4, r5
        lda     r0, [map_on]
        cmpq    r0, 0
        bne     dm_on
        movi8   r0, MAP_COL     ; TEXT_FILL col, row, w, h, char, colours
        movi8   r1, MAP_ROW
        movi8   r2, N
        movi8   r3, N
        push    r4, r5
        movi8   r4, ' '
        movi8   r5, 1
        sys     TEXT_FILL
        pop     r4, r5
        pop     r4, r5
        ret
dm_on:  movi8   r4, 0           ; grid row r goes on text row MAP_ROW + 14 - r (+z up)
dm_row: movi8   r5, 0
dm_col: mov     r0, r4
        mov     r1, r5
        call    solid_rc
        movi8   r1, ' '
        cmpq    r0, 0
        beq     dm_put
        movi    r1, BLOCK_CHAR
dm_put: movi    r0, row_buf
        add     r0, r5
        stb     r1, [r0]
        inc     r5
        cmpi8   r5, N
        bcs     dm_col
        cmpi8   r4, GOAL        ; the gem
        bne     dm_text
        movi8   r0, '*'
        stba    r0, [row_buf+GOAL]
dm_text:
        movi8   r0, MAP_COL     ; TEXT_PUT col, row, colours, addr, n
        movi8   r1, MAP_ROW + N - 1
        sub     r1, r4
        movi    r2, 0x1003      ; green on black
        movi    r3, row_buf
        push    r4
        movi8   r4, N
        sys     TEXT_PUT
        pop     r4
        inc     r4
        cmpi8   r4, N
        bcs     dm_row
        pop     r4, r5
        ret

; marker_move: the player's '@' on the map, moved when its block changes.
marker_move:
        push    r4
        lda     r0, [map_on]
        cmpq    r0, 0
        beq     mk_out
        lda     r0, [pz]        ; r4 = row x 256 + column
        shrq    r0, 10
        shlq    r0, 8
        lda     r1, [px]
        shrq    r1, 10
        or      r0, r1
        mov     r4, r0
        lda     r1, [marker]
        cmp     r0, r1
        beq     mk_out
        cmpi    r1, 0xFFFF      ; the old place: a path again
        beq     mk_new
        mov     r0, r1
        movi8   r2, ' '
        call    map_char
mk_new: sta     r4, [marker]
        mov     r0, r4
        movi8   r2, '@'
        call    map_char
mk_out: pop     r4
        ret

; map_char: character r2 (yellow on black) at the map place r0 = row x 256 + column.
map_char:
        push    r4
        stba    r2, [row_buf]
        mov     r1, r0
        shrq    r1, 8
        neg     r1
        addi    r1, MAP_ROW + N - 1
        andi    r0, 255
        addi    r0, MAP_COL
        movi    r2, 0x1005
        movi    r3, row_buf
        movi8   r4, 1
        sys     TEXT_PUT
        pop     r4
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

px:         .word 0             ; the player, 1/16 units
pz:         .word 0
yaw:        .word 0
dir:        .word 0             ; the walker: its way (0 +z, 1 +x, 2 -z, 3 -x) and target
cell_r:     .word 0
cell_c:     .word 0
t_fwd:      .word 0
t_back:     .word 0
t_left:     .word 0
t_right:    .word 0
demo:       .word 0
map_on:     .word 0
marker:     .word 0
tick:       .word 0
best:       .word 0
t0:         .word 0, 0
nv:         .word 0
nt:         .word 0
vp:         .word 0
tp:         .word 0
ways:       .word 0, 0, 0, 0
drs:        .word 1, 0, -1, 0   ; per way: row step, column step
dcs:        .word 0, 1, 0, -1
hand_order: .byte 1, 0, 3, 2    ; right, ahead, left, back
; per side (+z, +x, -z, -x): the corners top left, top right, bottom right, bottom left as
; seen from the path, each x, y, z (0 low, 1 high)
face_corners:
        .byte   1,1,1, 0,1,1, 0,0,1, 1,0,1
        .byte   1,1,0, 1,1,1, 1,0,1, 1,0,0
        .byte   0,1,0, 1,1,0, 1,0,0, 0,0,0
        .byte   0,1,1, 0,1,0, 0,0,0, 0,0,1
normals:
        .byte   0, 0, 127
        .byte   127, 0, 0
        .byte   0, 0, -127
        .byte   -127, 0, 0

title_text: .asciz " MAZE3D  time "
best_label: .asciz "best "
none_text:  .asciz "-"
sec_text:   .asciz " s  "
help_text:  .asciz " arrows: walk, turn   M: map   Esc: quit"
demo_text:  .asciz " DEMO - an arrow key or the stick: play"
making_text: .asciz "\n\n\n\n\n\n\n\n\n\n\n            a new maze..."
found_text: .asciz " FOUND IT!  "
best_text:  .asciz " NEW BEST! "
failed:     .asciz "mesh refused, error "

camera:     .word   0, EYE, 0           ; x, y, z
            .word   0, 0, 0             ; yaw, pitch, roll
            .byte   90                  ; fov
            .word   8, 1400             ; near, far
maze_obj:   .byte   0, M_MAZE, VISIBLE
            .word   0, 0, 0, 0, 0, 0, 256
floor_obj:  .byte   1, M_FLOOR, VISIBLE
            .word   0, 0, 0, 0, 0, 0, 256
gem_obj:    .byte   2, M_GEM, VISIBLE
            .word   GOAL * BLOCK + BLOCK // 2, 34, GOAL * BLOCK + BLOCK // 2, 0, 0, 0, 256

; id, kind_flags, colour, shades, pattern, tex_size
materials:  .byte   0, FLAT, 64, 16, 0, 0           ; hedge
            .byte   1, TEXTURE, 12, 0, 1, 0         ; floor: pattern 1, bank 12
            .byte   2, FLAT, 96, 16, 0, 0           ; gem: gold
            .byte   3, FLAT, 112, 16, 0, 0          ; gem: cyan
            .byte   4, FLAT, 80, 16, 0, 0           ; hedge, a second green

meshes:     .word   M_MAZE, 0, 0, verts, tris        ; the counts: from build_mesh
            .word   M_FLOOR, floor_nv, floor_nt, floor_verts, floor_tris
            .word   M_GEM, gem_nv, gem_nt, gem_verts, gem_tris

sky:        .word   0x759F
floor_colours: .word 0xD5F1, 0xBCED     ; sand, darker sand
; 64 hedge, 80 hedge 2, 96 gold, 112 cyan (dark to bright)
ramps:
        .word   0x08E1, 0x0942, 0x1182, 0x11E2, 0x1243, 0x1A83, 0x1AE4, 0x1B44
        .word   0x23A5, 0x23E5, 0x2446, 0x2CA6, 0x2CE6, 0x2D47, 0x35A7, 0x35E8
        .word   0x0901, 0x1161, 0x11C1, 0x1A21, 0x2282, 0x22E2, 0x2B42, 0x2BA3
        .word   0x3403, 0x3463, 0x3CC3, 0x3D24, 0x4584, 0x45E4, 0x4E64, 0x4EC5
        .word   0x2901, 0x3161, 0x41C2, 0x5222, 0x6282, 0x6AE3, 0x7B43, 0x8BA3
        .word   0x9C04, 0xA464, 0xB4C4, 0xC525, 0xD585, 0xDDE5, 0xEE66, 0xFEC6
        .word   0x0925, 0x1186, 0x11E8, 0x1A4A, 0x22AC, 0x232D, 0x2B8F, 0x2BF1
        .word   0x3453, 0x34B4, 0x3D36, 0x3D98, 0x45FA, 0x465B, 0x4EBD, 0x4F3F

; 16 x 16: sand with darker stones (a floor tile a block)
floor_pattern:
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x12
        .byte   0x11, 0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x12, 0x22, 0x21, 0x11, 0x11, 0x11, 0x21, 0x11
        .byte   0x11, 0x22, 0x11, 0x11, 0x11, 0x12, 0x22, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x21, 0x11
        .byte   0x11, 0x11, 0x11, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x12, 0x22, 0x21, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x22, 0x11, 0x11, 0x11, 0x21
        .byte   0x21, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x22, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x12, 0x22, 0x21, 0x11
        .byte   0x11, 0x21, 0x11, 0x11, 0x11, 0x22, 0x11, 0x11
        .byte   0x12, 0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x21, 0x11, 0x11, 0x11, 0x11, 0x12, 0x11
        .byte   0x11, 0x11, 0x11, 0x21, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11

row_buf:    .zero   16
grid:       .zero   N * N
stack:      .zero   64

; the models: python3 tools/gen_models.py floor gem
; floor: generated by tools/gen_mesh.py from tools/gen_models.py floor
; 4 vertices (x, y, z, nx, ny, nz), 2 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
floor_nv = 4
floor_nt = 2
floor_verts:
        .word   0, 0, 0
        .byte   0, 127, 0
        .word   960, 0, 960
        .byte   0, 127, 0
        .word   960, 0, 0
        .byte   0, 127, 0
        .word   0, 0, 960
        .byte   0, 127, 0
floor_tris:
        .word   0, 1, 2
        .byte   1, 0, 16, 240, 32, 240, 16
        .word   0, 3, 1
        .byte   1, 0, 16, 0, 32, 240, 32
; gem: generated by tools/gen_mesh.py from tools/gen_models.py gem
; 36 vertices (x, y, z, nx, ny, nz), 12 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
gem_nv = 36
gem_nt = 12
gem_verts:
        .word   16, 4, 0
        .byte   93, 68, 54
        .word   0, 26, 0
        .byte   93, 68, 54
        .word   8, 4, 14
        .byte   93, 68, 54
        .word   8, 4, 14
        .byte   100, -53, 58
        .word   0, -26, 0
        .byte   100, -53, 58
        .word   16, 4, 0
        .byte   100, -53, 58
        .word   8, 4, 14
        .byte   0, 68, 107
        .word   0, 26, 0
        .byte   0, 68, 107
        .word   -8, 4, 14
        .byte   0, 68, 107
        .word   -8, 4, 14
        .byte   0, -53, 115
        .word   0, -26, 0
        .byte   0, -53, 115
        .word   8, 4, 14
        .byte   0, -53, 115
        .word   -8, 4, 14
        .byte   -93, 68, 54
        .word   0, 26, 0
        .byte   -93, 68, 54
        .word   -16, 4, 0
        .byte   -93, 68, 54
        .word   -16, 4, 0
        .byte   -100, -53, 58
        .word   0, -26, 0
        .byte   -100, -53, 58
        .word   -8, 4, 14
        .byte   -100, -53, 58
        .word   -16, 4, 0
        .byte   -93, 68, -54
        .word   0, 26, 0
        .byte   -93, 68, -54
        .word   -8, 4, -14
        .byte   -93, 68, -54
        .word   -8, 4, -14
        .byte   -100, -53, -58
        .word   0, -26, 0
        .byte   -100, -53, -58
        .word   -16, 4, 0
        .byte   -100, -53, -58
        .word   -8, 4, -14
        .byte   0, 68, -107
        .word   0, 26, 0
        .byte   0, 68, -107
        .word   8, 4, -14
        .byte   0, 68, -107
        .word   8, 4, -14
        .byte   0, -53, -115
        .word   0, -26, 0
        .byte   0, -53, -115
        .word   -8, 4, -14
        .byte   0, -53, -115
        .word   8, 4, -14
        .byte   93, 68, -54
        .word   0, 26, 0
        .byte   93, 68, -54
        .word   16, 4, 0
        .byte   93, 68, -54
        .word   16, 4, 0
        .byte   100, -53, -58
        .word   0, -26, 0
        .byte   100, -53, -58
        .word   8, 4, -14
        .byte   100, -53, -58
gem_tris:
        .word   0, 1, 2
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   3, 4, 5
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   6, 7, 8
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   9, 10, 11
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   15, 16, 17
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   18, 19, 20
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   21, 22, 23
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   3, 0, 0, 0, 0, 0, 0

; the maze's mesh, built each round (at most 4 x 97 faces: 1552 vertices, 776 triangles)
verts:      .zero   1560 * 9
tris:       .zero   780 * 13
