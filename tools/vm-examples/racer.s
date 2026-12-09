; RACER: drive down a three-lane road in 3D. Left / right (arrows, A / D or the stick) change
; lane; cones, crates and oncoming cars must be dodged, coins picked up. The road gets
; faster as the score grows. The best score is kept in the save area. Nobody playing: the
; car drives itself (DEMO) until a key or the stick takes over. Esc: quit.
; The car stays at z = 0 and the world moves towards it: road pieces and trees that pass
; the camera go back to the far end, obstacles and coins come from a pool of objects.
; Models: tools/gen_models.py (car, traffic, cone, crate, tree, coin, road, ground).
;   python3 tools/hzasm.py tools/vm-examples/racer.s
;   build-sim/hzsim tools/vm-examples/racer.hzp

        .title  "RACER"

LAYERS_TEXT_3D = 0x18
VISIBLE    = 0x80
FLAT       = 0
TEXTURE    = 2
UNLIT      = 0x80
REC        = 17             ; an object record: id, mesh, flags, x, y, z, yaw, pitch, roll, scale
O_MESH     = 1
O_FLAGS    = 2
O_X        = 3
O_Y        = 5
O_Z        = 7
O_YAW      = 9
O_SCALE    = 15
CAR        = 0              ; object ids
SEG0       = 1              ; 6 road pieces
SEGS       = 6
GROUND     = 7
TREE0      = 8              ; 8 trees
TREES      = 8
OBS0       = 16             ; 6 obstacles
OBSS       = 6
COIN0      = 22             ; 5 coins
COINS      = 5
NOBJ       = 27
M_CAR      = 0              ; mesh ids
M_TRAFFIC  = 1
M_CONE     = 2
M_CRATE    = 3
M_TREE     = 4
M_COIN     = 5
M_ROAD     = 6
M_GROUND   = 7
LANE_W     = 80
SEG_LEN    = 400
SPAWN_Z    = 2300
START_SPEED = 8
MAX_SPEED  = 22
KEY_ESCAPE = 0x29
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
SFX_KEY    = 2
SFX_OK     = 3
SFX_COIN   = 5
SFX_HIT    = 12
LED_FLASH  = 3

start:  sys     GFX_INIT
        movi8   r0, 0           ; the sky (the backdrop)
        movi    r1, sky
        movi8   r2, 1
        sys     PALETTE
        movi8   r0, 64          ; colour ramps 64..159, road colours 193..194
        movi    r1, ramps
        movi8   r2, 96
        sys     PALETTE
        movi    r0, 193
        movi    r1, road_colours
        movi8   r2, 2
        sys     PALETTE
        movi8   r0, 1           ; pattern 1: the road
        movi    r1, road_pattern
        sys     PATTERN_LOAD
        movi    r4, materials   ; 13 materials of 6 bytes
        movi8   r5, 13
mat:    ldb     r0, [r4]
        ldb     r1, [r4+1]
        ldb     r2, [r4+2]
        ldb     r3, [r4+3]
        push    r4, r5
        ldb     r5, [r4+5]
        ldb     r4, [r4+4]
        sys     G3D_MATERIAL
        pop     r4, r5
        addi    r4, 6
        dbnz    r5, mat
        movi    r4, meshes      ; 8 meshes: id, vertices, triangles, vertex table, triangle table
        movi8   r5, 8
load:   ld      r0, [r4]
        ld      r1, [r4+2]
        ld      r2, [r4+4]
        sys     G3D_MESH
        cmpq    r0, 0
        bne     load_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+6]
        ld      r3, [r4+2]
        sys     G3D_VERTS
        cmpq    r0, 0
        bne     load_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+8]
        ld      r3, [r4+4]
        sys     G3D_TRIS
        cmpq    r0, 0
        bne     load_fail
        addi    r4, 10
        dbnz    r5, load
        bra     loaded
load_fail:
        push    r0
        movi    r0, failed
        sys     PRINT
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, 1
        sys     EXIT
loaded: movi8   r0, LAYERS_TEXT_3D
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
        movi8   r0, 1
        sta     r0, [demo]

new_game:
        call    setup
loop:   call    input
        lda     r0, [demo]
        cmpq    r0, 0
        beq     drive
        call    autopilot
drive:  call    world
        call    car_move
        call    hits
        call    show
        sys     FRAME
        lda     r0, [crashed]
        cmpq    r0, 0
        beq     loop
        call    crash
        call    game_over
        bra     new_game

quit:   movi8   r0, 0
        sys     EXIT

; rec: r0 = the address of object r0's record.
rec:    mov     r1, r0
        shlq    r0, 4
        add     r0, r1
        addi    r0, objs
        ret

; setup: a new game: every object in place, the counters at 0.
setup:  push    r4, r5, r6
        movi8   r5, 0           ; every record: its id, hidden, at 0, scale 1
su_all: mov     r0, r5
        call    rec
        mov     r4, r0
        stb     r5, [r4]
        movi8   r0, 0
        stb     r0, [r4+O_MESH]
        stb     r0, [r4+O_FLAGS]
        st      r0, [r4+O_X]
        st      r0, [r4+O_Y]
        st      r0, [r4+O_Z]
        st      r0, [r4+O_YAW]
        st      r0, [r4+O_YAW+2]
        st      r0, [r4+O_YAW+4]
        movi    r0, 256
        st      r0, [r4+O_SCALE]
        inc     r5
        cmpi8   r5, NOBJ
        bcs     su_all
        movi8   r0, CAR         ; the car
        call    rec
        mov     r4, r0
        movi8   r0, M_CAR
        stb     r0, [r4+O_MESH]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        movi8   r0, SEG0        ; road pieces at z = 0, 400, ... 2000
        call    rec
        mov     r4, r0
        movi8   r5, SEGS
        movi8   r6, 0
su_seg: movi8   r0, M_ROAD
        stb     r0, [r4+O_MESH]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        st      r6, [r4+O_Z]
        addi    r6, SEG_LEN
        addi    r4, REC
        dbnz    r5, su_seg
        movi8   r0, M_GROUND    ; the grass (r4 is the ground's record now)
        stb     r0, [r4+O_MESH]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        movi    r0, -1
        st      r0, [r4+O_Y]
        addi    r4, REC         ; trees every 300, left and right in turn
        movi8   r5, TREES
        movi8   r6, 100
su_tree:
        movi8   r0, M_TREE
        stb     r0, [r4+O_MESH]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        st      r6, [r4+O_Z]
        mov     r0, r5
        andi    r0, 1
        call    tree_x
        st      r0, [r4+O_X]
        addi    r6, 300
        addi    r4, REC
        dbnz    r5, su_tree
        movi8   r0, 0
        sta     r0, [score]
        sta     r0, [part]
        sta     r0, [crashed]
        sta     r0, [car_x]
        sta     r0, [cam_x]
        movi8   r0, 1           ; the middle lane
        sta     r0, [lane]
        movi8   r0, START_SPEED
        sta     r0, [speed]
        movi    r0, 600
        sta     r0, [gap]
        call    hud
        pop     r4, r5, r6
        ret

; tree_x: r0 = a tree's x: left (r0 = 0) or right (r0 = 1), 170 to 290 from the middle.
tree_x: push    r0
        sys     RANDOM
        movi8   r1, 120
        modu    r0, r1
        addi    r0, 170
        pop     r1
        cmpq    r1, 0
        bne     tx_out
        neg     r0
tx_out: ret

; ---- each frame ----

; world: everything but the car comes closer; what passed goes back or away; new obstacles.
world:  push    r4, r5, r6
        lda     r6, [speed]
        movi8   r0, SEG0
        call    rec
        mov     r4, r0
        movi8   r5, SEGS
w_seg:  ld      r0, [r4+O_Z]
        sub     r0, r6
        cmpi    r0, -SEG_LEN
        bge     w_seg_ok
        addi    r0, SEGS * SEG_LEN
w_seg_ok:
        st      r0, [r4+O_Z]
        addi    r4, REC
        dbnz    r5, w_seg
        addi    r4, REC         ; over the ground
        movi8   r5, TREES
w_tree: ld      r0, [r4+O_Z]
        sub     r0, r6
        cmpi    r0, -250
        bge     w_tree_ok
        addi    r0, TREES * 300
        st      r0, [r4+O_Z]
        ld      r0, [r4+O_X]    ; the same side, another distance
        movi8   r1, 0
        cmpq    r0, 0
        blt     w_left
        movi8   r1, 1
w_left: mov     r0, r1
        call    tree_x
        st      r0, [r4+O_X]
        bra     w_tree_next
w_tree_ok:
        st      r0, [r4+O_Z]
w_tree_next:
        addi    r4, REC
        dbnz    r5, w_tree
        movi8   r5, OBSS + COINS ; obstacles and coins
w_obj:  ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     w_obj_next
        ld      r0, [r4+O_Z]
        sub     r0, r6
        st      r0, [r4+O_Z]
        cmpi    r0, -200
        bge     w_spin
        movi8   r0, 0           ; behind the camera: gone
        stb     r0, [r4+O_FLAGS]
w_spin: ldb     r0, [r4+O_MESH] ; coins turn
        cmpq    r0, M_COIN
        bne     w_obj_next
        ld      r0, [r4+O_YAW]
        addi    r0, 1500
        st      r0, [r4+O_YAW]
w_obj_next:
        addi    r4, REC
        dbnz    r5, w_obj
        lda     r0, [gap]       ; time for new obstacles?
        sub     r0, r6
        sta     r0, [gap]
        bgt     w_score
        call    spawn
w_score:
        lda     r0, [part]      ; a point every 50 units
        add     r0, r6
        cmpi8   r0, 50
        bcs     w_part
        addi    r0, -50
        lda     r1, [score]
        inc     r1
        sta     r1, [score]
w_part: sta     r0, [part]
        lda     r0, [score]     ; faster: + 1 every 150 points
        movi8   r1, 150
        divu    r0, r1
        addi    r0, START_SPEED
        cmpi8   r0, MAX_SPEED
        bls     w_speed
        movi8   r0, MAX_SPEED
w_speed:
        sta     r0, [speed]
        pop     r4, r5, r6
        ret

; spawn: one obstacle far away (two, later on: never all three lanes), and often a coin in a
; free lane.
spawn:  push    r4, r5, r6
        sys     RANDOM          ; the next one: 380 .. 659 units on
        movi    r1, 280
        modu    r0, r1
        addi    r0, 380
        sta     r0, [gap]
        sys     RANDOM
        movi8   r1, 3
        modu    r0, r1
        mov     r5, r0          ; r5 = the first lane
        call    put_obstacle
        movi8   r6, 9           ; r6 = the second lane (9: none)
        lda     r0, [score]
        cmpi8   r0, 120
        bcs     sp_coin
        sys     RANDOM
        andi    r0, 1
        beq     sp_coin
        sys     RANDOM          ; another lane: lane + 1 or + 2, mod 3
        andi    r0, 1
        inc     r0
        add     r0, r5
        movi8   r1, 3
        modu    r0, r1
        mov     r6, r0
        call    put_obstacle
sp_coin:
        sys     RANDOM
        andi    r0, 1
        beq     sp_out
        cmpi8   r6, 9           ; two obstacles: the coin goes in the third lane
        beq     sp_one
        movi8   r0, 3
        sub     r0, r5
        sub     r0, r6
        bra     sp_put
sp_one: sys     RANDOM
        andi    r0, 1
        inc     r0
        add     r0, r5
        movi8   r1, 3
        modu    r0, r1
sp_put: call    put_coin
sp_out: pop     r4, r5, r6
        ret

; put_obstacle: a cone, crate or car in lane r0, far away (if a slot is free).
put_obstacle:
        push    r4, r5
        call    lane_x
        mov     r5, r0
        movi8   r0, OBS0
        movi8   r1, OBSS
        call    free_slot
        cmpq    r0, 0
        beq     po_out
        mov     r4, r0
        st      r5, [r4+O_X]
        movi8   r0, 0
        st      r0, [r4+O_Y]
        movi    r0, SPAWN_Z
        st      r0, [r4+O_Z]
        sys     RANDOM          ; which: car, cone or crate
        movi8   r1, 3
        modu    r0, r1
        inc     r0              ; meshes 1..3
        stb     r0, [r4+O_MESH]
        movi    r1, 0x8000      ; a car comes towards us
        cmpq    r0, M_TRAFFIC
        beq     po_yaw
        movi8   r1, 0
po_yaw: st      r1, [r4+O_YAW]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
po_out: pop     r4, r5
        ret

; put_coin: a coin in lane r0, far away.
put_coin:
        push    r4, r5
        call    lane_x
        mov     r5, r0
        movi8   r0, COIN0
        movi8   r1, COINS
        call    free_slot
        cmpq    r0, 0
        beq     pc_out
        mov     r4, r0
        st      r5, [r4+O_X]
        movi8   r0, 22
        st      r0, [r4+O_Y]
        movi    r0, SPAWN_Z
        st      r0, [r4+O_Z]
        movi8   r0, M_COIN
        stb     r0, [r4+O_MESH]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
pc_out: pop     r4, r5
        ret

; lane_x: r0 = the x of lane r0 (0, 1, 2).
lane_x: movi8   r1, LANE_W
        mul     r0, r1
        addi    r0, -LANE_W
        ret

; free_slot: r0 = the record of a hidden object among r1 objects from id r0, or 0.
free_slot:
        push    r4
        push    r1
        call    rec
        pop     r1
        mov     r4, r0
fs_try: ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     fs_found
        addi    r4, REC
        dbnz    r1, fs_try
        movi8   r0, 0
        pop     r4
        ret
fs_found:
        mov     r0, r4
        pop     r4
        ret

; car_move: the car slides towards its lane and turns a little while it does.
car_move:
        push    r4
        lda     r0, [lane]
        call    lane_x
        lda     r1, [car_x]
        sub     r0, r1          ; how far still
        mov     r2, r0
        sarq    r2, 2           ; a quarter of it
        bne     cm_step
        mov     r2, r0          ; the last few units at once
cm_step:
        add     r1, r2
        sta     r1, [car_x]
        movi8   r0, CAR
        call    rec
        mov     r4, r0
        st      r1, [r4+O_X]
        movi8   r3, 60          ; yaw: towards where it goes
        mul     r2, r3
        st      r2, [r4+O_YAW]
        sarq    r1, 1           ; the camera follows half way
        sta     r1, [cam_x]
        pop     r4
        ret

; hits: an obstacle on the car's lane close by: crash. A coin: picked up.
hits:   push    r4, r5
        movi8   r0, OBS0
        call    rec
        mov     r4, r0
        movi8   r5, OBSS + COINS
h_next: ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     h_skip
        ld      r0, [r4+O_X]
        lda     r1, [car_x]
        sub     r0, r1
        bpl     h_dx
        neg     r0
h_dx:   ld      r1, [r4+O_Z]
        ldb     r2, [r4+O_MESH]
        cmpq    r2, M_COIN
        beq     h_coin
        cmpi8   r0, 46          ; |dx| < 46 and -50 < z < 66
        bcc     h_skip
        cmpi    r1, -50
        ble     h_skip
        cmpi    r1, 66
        bge     h_skip
        movi8   r0, 1
        sta     r0, [crashed]
        bra     h_skip
h_coin: cmpi8   r0, 36          ; |dx| < 36 and |z| < 40
        bcc     h_skip
        cmpi    r1, -40
        ble     h_skip
        cmpi    r1, 40
        bge     h_skip
        movi8   r0, 0
        stb     r0, [r4+O_FLAGS]
        call    coin_got
h_skip: addi    r4, REC
        dbnz    r5, h_next
        pop     r4, r5
        ret

coin_got:
        push    r4, r5
        lda     r0, [score]
        addi    r0, 25
        sta     r0, [score]
        movi8   r0, SFX_COIN
        movi8   r1, 1
        sys     SFX
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 200
        movi8   r3, 0
        movi8   r4, 120
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        ret

; show: every object, the camera and the score to the GPU.
show:   push    r4, r5
        movi    r4, objs
        movi8   r5, NOBJ
s_obj:  mov     r0, r4
        sys     G3D_OBJECT
        addi    r4, REC
        dbnz    r5, s_obj
        lda     r0, [cam_x]
        sta     r0, [camera]
        movi    r0, camera
        sys     G3D_CAMERA
        lda     r0, [score]
        lda     r1, [shown]
        cmp     r0, r1
        beq     s_out
        call    hud
s_out:  pop     r4, r5
        ret

; ---- keys and the stick ----

input:  sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     in_stick
        cmpi8   r1, KEY_ESCAPE
        bne     in_key
        jmp     quit
in_key: movi    r2, -1
        cmpi8   r1, KEY_LEFT
        beq     in_steer
        cmpi8   r0, 'a'
        beq     in_steer
        movi8   r2, 1
        cmpi8   r1, KEY_RIGHT
        beq     in_steer
        cmpi8   r0, 'd'
        bne     input
in_steer:
        mov     r0, r2
        call    steer
        bra     input
in_stick:
        sys     STICK           ; a push past 600 is one lane; back to the middle first
        lda     r2, [stick_held]
        cmpi    r0, -600
        blt     in_sl
        cmpi    r0, 600
        bgt     in_sr
        cmpi    r0, -300
        blt     in_out
        cmpi    r0, 300
        bgt     in_out
        movi8   r0, 0
        sta     r0, [stick_held]
in_out: ret
in_sl:  movi    r0, -1
        bra     in_sgo
in_sr:  movi8   r0, 1
in_sgo: cmpq    r2, 0
        bne     in_out
        movi8   r1, 1
        sta     r1, [stick_held]
; steer: a player moves the car one lane (r0 = -1 or 1).
steer:  push    r0
        lda     r0, [demo]
        cmpq    r0, 0
        beq     st_play
        movi8   r0, 0           ; the demo ends: the player has this car now
        sta     r0, [demo]
        call    hud
st_play:
        pop     r0
        lda     r1, [lane]
        add     r1, r0
        cmpi8   r1, 3           ; 0..2 only (-1 is 0xFFFF)
        bcc     st_out
        sta     r1, [lane]
st_out: ret

; autopilot: an obstacle close ahead in the car's lane: move to the freer lane next to it.
autopilot:
        push    r4, r5, r6
        movi    r0, 9999        ; the nearest obstacle ahead in each lane
        sta     r0, [near]
        sta     r0, [near+2]
        sta     r0, [near+4]
        movi8   r0, OBS0
        call    rec
        mov     r4, r0
        movi8   r5, OBSS
ap_obs: ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     ap_next
        ld      r1, [r4+O_Z]
        cmpi    r1, -40
        blt     ap_next
        ld      r0, [r4+O_X]    ; lane = (x + 80) / 80
        addi    r0, LANE_W
        movi8   r2, LANE_W
        divu    r0, r2
        shlq    r0, 1
        addi    r0, near
        ld      r2, [r0]
        cmp     r1, r2
        bge     ap_next
        st      r1, [r0]
ap_next:
        addi    r4, REC
        dbnz    r5, ap_obs
        lda     r6, [lane]
        mov     r0, r6
        call    near_of
        cmpi    r0, 520
        bge     ap_out          ; the lane is free enough
        mov     r4, r0          ; r4 = how near here
        movi    r5, -1          ; r5 = the best way so far (none), its room in r3
        movi    r3, -32768
        cmpq    r6, 0           ; left?
        beq     ap_right
        mov     r0, r6
        dec     r0
        call    near_of
        cmp     r0, r4
        ble     ap_right
        mov     r3, r0
        movi    r5, -1
        bra     ap_r2
ap_right:
        movi8   r5, 0           ; none so far
ap_r2:  cmpi8   r6, 2           ; right?
        beq     ap_go
        mov     r0, r6
        inc     r0
        call    near_of
        cmp     r0, r4
        ble     ap_go
        cmp     r0, r3
        ble     ap_go
        movi8   r5, 1
ap_go:  cmpq    r5, 0
        beq     ap_out
        add     r6, r5
        sta     r6, [lane]
ap_out: pop     r4, r5, r6
        ret

; near_of: r0 = the nearest obstacle ahead in lane r0.
near_of:
        shlq    r0, 1
        addi    r0, near
        ld      r0, [r0]
        ret

; ---- the end of a game ----

; crash: the car spins and jumps, the road stops.
crash:  push    r4, r5, r6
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
        movi8   r0, CAR
        call    rec
        mov     r4, r0
        movi8   r5, 50          ; frames
        movi8   r6, 9           ; upward speed
cr_loop:
        ld      r0, [r4+O_YAW]
        addi    r0, 2600
        st      r0, [r4+O_YAW]
        ld      r0, [r4+O_Y]
        add     r0, r6
        bpl     cr_y
        movi8   r0, 0
cr_y:   st      r0, [r4+O_Y]
        dec     r6
        mov     r0, r4
        sys     G3D_OBJECT
        sys     FRAME
        dbnz    r5, cr_loop
        pop     r4, r5, r6
        ret

; game_over: the best score saved if beaten (not in the demo), then a pause; a key after the
; first second makes the next game the player's.
game_over:
        push    r4, r5
        movi8   r0, 14
        movi8   r1, 12
        sys     LOCATE
        movi    r0, 0x1002
        sys     COLOR
        movi    r0, over_text
        sys     PRINT
        call    hide
        lda     r0, [demo]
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
        movi    r0, best_text
        sys     PRINT
        call    hide
        movi8   r0, SFX_OK
        movi8   r1, 0
        sys     SFX
go_wait:
        movi8   r4, 150
go_loop:
        sys     FRAME
        sys     KEY_GET
        cmpq    r1, 0
        beq     go_next
        cmpi8   r1, KEY_ESCAPE
        beq     go_quit
        cmpi8   r4, 90
        bcc     go_next
        movi8   r0, 0
        sta     r0, [demo]
        bra     go_done
go_next:
        dbnz    r4, go_loop
go_done:
        pop     r4, r5
        ret
go_quit:
        jmp     quit

; hud: the score and the help (or DEMO) on rows 0 and 1.
hud:    movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        lda     r0, [score]
        sta     r0, [shown]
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

score:      .word 0
best:       .word 0
shown:      .word 0
part:       .word 0
speed:      .word 0
gap:        .word 0
lane:       .word 1
car_x:      .word 0
cam_x:      .word 0
crashed:    .word 0
demo:       .word 0
stick_held: .word 0
near:       .word 0, 0, 0
title_text: .asciz " RACER   score "
best_label: .asciz "   best "
help_text:  .asciz "left / right: change lane   Esc: quit"
demo_text:  .asciz "DEMO - left / right or the stick: drive"
over_text:  .asciz " CRASH! "
best_text:  .asciz " NEW BEST! "
failed:     .asciz "mesh refused, error "

camera:     .word   0, 70, -170         ; x, y, z
            .word   0, -2300, 0         ; yaw, pitch (looking down a little), roll
            .byte   80                  ; fov
            .word   16, 2600            ; near, far

; id, kind_flags, colour, shades, pattern, tex_size
materials:  .byte   0, FLAT, 64, 16, 0, 0           ; car: red
            .byte   1, FLAT, 232, 24, 0, 0          ; windows: greys
            .byte   2, FLAT, 232, 6, 0, 0           ; tyres, bands: dark grey
            .byte   3, FLAT | UNLIT, 5, 1, 0, 0     ; lamps: yellow, always bright
            .byte   4, FLAT, 80, 16, 0, 0           ; other cars: blue
            .byte   5, FLAT, 240, 16, 0, 0          ; cone foot: light grey
            .byte   6, FLAT, 96, 16, 0, 0           ; cone: orange
            .byte   7, FLAT, 112, 16, 0, 0          ; crate: brown
            .byte   8, FLAT, 112, 8, 0, 0           ; tree trunk: dark brown
            .byte   9, FLAT, 128, 16, 0, 0          ; leaves: green
            .byte   10, FLAT, 144, 16, 0, 0         ; coin: gold
            .byte   11, TEXTURE, 12, 0, 1, 0        ; road: pattern 1, bank 12 (192..207)
            .byte   12, FLAT, 128, 10, 0, 0         ; grass: darker green

meshes:     .word   M_CAR, car_nv, car_nt, car_verts, car_tris
            .word   M_TRAFFIC, traffic_nv, traffic_nt, traffic_verts, traffic_tris
            .word   M_CONE, cone_nv, cone_nt, cone_verts, cone_tris
            .word   M_CRATE, crate_nv, crate_nt, crate_verts, crate_tris
            .word   M_TREE, tree_nv, tree_nt, tree_verts, tree_tris
            .word   M_COIN, coin_nv, coin_nt, coin_verts, coin_tris
            .word   M_ROAD, road_nv, road_nt, road_verts, road_tris
            .word   M_GROUND, ground_nv, ground_nt, ground_verts, ground_tris

sky:        .word   0x6D5F              ; light blue
road_colours: .word 0x4208, 0xEF7D      ; asphalt, the white line
; colour ramps, dark to bright: 64 red, 80 blue, 96 orange, 112 brown, 128 green, 144 gold
ramps:
        .word   0x3041, 0x3841, 0x4861, 0x5861, 0x6081, 0x7082, 0x80A2, 0x88A2
        .word   0x98C2, 0xA8C2, 0xB8E3, 0xC0E3, 0xD103, 0xE103, 0xE924, 0xF924
        .word   0x08A6, 0x08E7, 0x1109, 0x114B, 0x116C, 0x19AE, 0x19D0, 0x1A11
        .word   0x2253, 0x2275, 0x2AB7, 0x2AD8, 0x2B1A, 0x333C, 0x337D, 0x339F
        .word   0x30C0, 0x38E0, 0x4920, 0x5961, 0x61A1, 0x71C1, 0x8201, 0x8A41
        .word   0x9A61, 0xAAA1, 0xBAE1, 0xC321, 0xD341, 0xE381, 0xEBC1, 0xFC02
        .word   0x20A1, 0x28C2, 0x3102, 0x3922, 0x4163, 0x4983, 0x51A3, 0x59E4
        .word   0x6204, 0x7245, 0x7A65, 0x82A5, 0x8AC6, 0x9306, 0x9B26, 0xA347
        .word   0x0921, 0x1181, 0x11E2, 0x1A22, 0x1A82, 0x22E3, 0x2343, 0x2383
        .word   0x2BE4, 0x2C44, 0x34A5, 0x34E5, 0x3545, 0x3DA6, 0x3E06, 0x4646
        .word   0x3141, 0x39A1, 0x49E2, 0x5A42, 0x62A2, 0x7303, 0x8363, 0x8BC3
        .word   0x9C24, 0xAC84, 0xBCE5, 0xC545, 0xD5A5, 0xE606, 0xEE66, 0xFEC6

; 16 x 16: asphalt (1) with a dashed white line (2) along the left edge
road_pattern:
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11
        .byte   0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11

objs:       .zero   NOBJ * REC

; the models: python3 tools/gen_models.py car traffic cone crate tree coin road ground
; car: generated by tools/gen_mesh.py from tools/gen_models.py car
; 192 vertices (x, y, z, nx, ny, nz), 96 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
car_nv = 192
car_nt = 96
car_verts:
        .word   -22, 6, -36
        .byte   -127, 0, 0
        .word   -22, 20, 36
        .byte   -127, 0, 0
        .word   -22, 20, -36
        .byte   -127, 0, 0
        .word   -22, 6, 36
        .byte   -127, 0, 0
        .word   22, 6, 36
        .byte   127, 0, 0
        .word   22, 20, -36
        .byte   127, 0, 0
        .word   22, 20, 36
        .byte   127, 0, 0
        .word   22, 6, -36
        .byte   127, 0, 0
        .word   -22, 6, 36
        .byte   0, -127, 0
        .word   22, 6, -36
        .byte   0, -127, 0
        .word   22, 6, 36
        .byte   0, -127, 0
        .word   -22, 6, -36
        .byte   0, -127, 0
        .word   -22, 20, -36
        .byte   0, 127, 0
        .word   22, 20, 36
        .byte   0, 127, 0
        .word   22, 20, -36
        .byte   0, 127, 0
        .word   -22, 20, 36
        .byte   0, 127, 0
        .word   -22, 6, -36
        .byte   0, 0, -127
        .word   22, 20, -36
        .byte   0, 0, -127
        .word   22, 6, -36
        .byte   0, 0, -127
        .word   -22, 20, -36
        .byte   0, 0, -127
        .word   -22, 20, 36
        .byte   0, 0, 127
        .word   22, 6, 36
        .byte   0, 0, 127
        .word   22, 20, 36
        .byte   0, 0, 127
        .word   -22, 6, 36
        .byte   0, 0, 127
        .word   -18, 20, -18
        .byte   -127, 0, 0
        .word   -18, 32, 14
        .byte   -127, 0, 0
        .word   -18, 32, -18
        .byte   -127, 0, 0
        .word   -18, 20, 14
        .byte   -127, 0, 0
        .word   18, 20, 14
        .byte   127, 0, 0
        .word   18, 32, -18
        .byte   127, 0, 0
        .word   18, 32, 14
        .byte   127, 0, 0
        .word   18, 20, -18
        .byte   127, 0, 0
        .word   -18, 20, 14
        .byte   0, -127, 0
        .word   18, 20, -18
        .byte   0, -127, 0
        .word   18, 20, 14
        .byte   0, -127, 0
        .word   -18, 20, -18
        .byte   0, -127, 0
        .word   -18, 32, -18
        .byte   0, 127, 0
        .word   18, 32, 14
        .byte   0, 127, 0
        .word   18, 32, -18
        .byte   0, 127, 0
        .word   -18, 32, 14
        .byte   0, 127, 0
        .word   -18, 20, -18
        .byte   0, 0, -127
        .word   18, 32, -18
        .byte   0, 0, -127
        .word   18, 20, -18
        .byte   0, 0, -127
        .word   -18, 32, -18
        .byte   0, 0, -127
        .word   -18, 32, 14
        .byte   0, 0, 127
        .word   18, 20, 14
        .byte   0, 0, 127
        .word   18, 32, 14
        .byte   0, 0, 127
        .word   -18, 20, 14
        .byte   0, 0, 127
        .word   -27, 0, -30
        .byte   -127, 0, 0
        .word   -27, 13, -18
        .byte   -127, 0, 0
        .word   -27, 13, -30
        .byte   -127, 0, 0
        .word   -27, 0, -18
        .byte   -127, 0, 0
        .word   -22, 0, -18
        .byte   127, 0, 0
        .word   -22, 13, -30
        .byte   127, 0, 0
        .word   -22, 13, -18
        .byte   127, 0, 0
        .word   -22, 0, -30
        .byte   127, 0, 0
        .word   -27, 0, -18
        .byte   0, -127, 0
        .word   -22, 0, -30
        .byte   0, -127, 0
        .word   -22, 0, -18
        .byte   0, -127, 0
        .word   -27, 0, -30
        .byte   0, -127, 0
        .word   -27, 13, -30
        .byte   0, 127, 0
        .word   -22, 13, -18
        .byte   0, 127, 0
        .word   -22, 13, -30
        .byte   0, 127, 0
        .word   -27, 13, -18
        .byte   0, 127, 0
        .word   -27, 0, -30
        .byte   0, 0, -127
        .word   -22, 13, -30
        .byte   0, 0, -127
        .word   -22, 0, -30
        .byte   0, 0, -127
        .word   -27, 13, -30
        .byte   0, 0, -127
        .word   -27, 13, -18
        .byte   0, 0, 127
        .word   -22, 0, -18
        .byte   0, 0, 127
        .word   -22, 13, -18
        .byte   0, 0, 127
        .word   -27, 0, -18
        .byte   0, 0, 127
        .word   -27, 0, 18
        .byte   -127, 0, 0
        .word   -27, 13, 30
        .byte   -127, 0, 0
        .word   -27, 13, 18
        .byte   -127, 0, 0
        .word   -27, 0, 30
        .byte   -127, 0, 0
        .word   -22, 0, 30
        .byte   127, 0, 0
        .word   -22, 13, 18
        .byte   127, 0, 0
        .word   -22, 13, 30
        .byte   127, 0, 0
        .word   -22, 0, 18
        .byte   127, 0, 0
        .word   -27, 0, 30
        .byte   0, -127, 0
        .word   -22, 0, 18
        .byte   0, -127, 0
        .word   -22, 0, 30
        .byte   0, -127, 0
        .word   -27, 0, 18
        .byte   0, -127, 0
        .word   -27, 13, 18
        .byte   0, 127, 0
        .word   -22, 13, 30
        .byte   0, 127, 0
        .word   -22, 13, 18
        .byte   0, 127, 0
        .word   -27, 13, 30
        .byte   0, 127, 0
        .word   -27, 0, 18
        .byte   0, 0, -127
        .word   -22, 13, 18
        .byte   0, 0, -127
        .word   -22, 0, 18
        .byte   0, 0, -127
        .word   -27, 13, 18
        .byte   0, 0, -127
        .word   -27, 13, 30
        .byte   0, 0, 127
        .word   -22, 0, 30
        .byte   0, 0, 127
        .word   -22, 13, 30
        .byte   0, 0, 127
        .word   -27, 0, 30
        .byte   0, 0, 127
        .word   -13, 12, 36
        .byte   -127, 0, 0
        .word   -13, 17, 38
        .byte   -127, 0, 0
        .word   -13, 17, 36
        .byte   -127, 0, 0
        .word   -13, 12, 38
        .byte   -127, 0, 0
        .word   -5, 12, 38
        .byte   127, 0, 0
        .word   -5, 17, 36
        .byte   127, 0, 0
        .word   -5, 17, 38
        .byte   127, 0, 0
        .word   -5, 12, 36
        .byte   127, 0, 0
        .word   -13, 12, 38
        .byte   0, -127, 0
        .word   -5, 12, 36
        .byte   0, -127, 0
        .word   -5, 12, 38
        .byte   0, -127, 0
        .word   -13, 12, 36
        .byte   0, -127, 0
        .word   -13, 17, 36
        .byte   0, 127, 0
        .word   -5, 17, 38
        .byte   0, 127, 0
        .word   -5, 17, 36
        .byte   0, 127, 0
        .word   -13, 17, 38
        .byte   0, 127, 0
        .word   -13, 12, 36
        .byte   0, 0, -127
        .word   -5, 17, 36
        .byte   0, 0, -127
        .word   -5, 12, 36
        .byte   0, 0, -127
        .word   -13, 17, 36
        .byte   0, 0, -127
        .word   -13, 17, 38
        .byte   0, 0, 127
        .word   -5, 12, 38
        .byte   0, 0, 127
        .word   -5, 17, 38
        .byte   0, 0, 127
        .word   -13, 12, 38
        .byte   0, 0, 127
        .word   22, 0, -30
        .byte   -127, 0, 0
        .word   22, 13, -18
        .byte   -127, 0, 0
        .word   22, 13, -30
        .byte   -127, 0, 0
        .word   22, 0, -18
        .byte   -127, 0, 0
        .word   27, 0, -18
        .byte   127, 0, 0
        .word   27, 13, -30
        .byte   127, 0, 0
        .word   27, 13, -18
        .byte   127, 0, 0
        .word   27, 0, -30
        .byte   127, 0, 0
        .word   22, 0, -18
        .byte   0, -127, 0
        .word   27, 0, -30
        .byte   0, -127, 0
        .word   27, 0, -18
        .byte   0, -127, 0
        .word   22, 0, -30
        .byte   0, -127, 0
        .word   22, 13, -30
        .byte   0, 127, 0
        .word   27, 13, -18
        .byte   0, 127, 0
        .word   27, 13, -30
        .byte   0, 127, 0
        .word   22, 13, -18
        .byte   0, 127, 0
        .word   22, 0, -30
        .byte   0, 0, -127
        .word   27, 13, -30
        .byte   0, 0, -127
        .word   27, 0, -30
        .byte   0, 0, -127
        .word   22, 13, -30
        .byte   0, 0, -127
        .word   22, 13, -18
        .byte   0, 0, 127
        .word   27, 0, -18
        .byte   0, 0, 127
        .word   27, 13, -18
        .byte   0, 0, 127
        .word   22, 0, -18
        .byte   0, 0, 127
        .word   22, 0, 18
        .byte   -127, 0, 0
        .word   22, 13, 30
        .byte   -127, 0, 0
        .word   22, 13, 18
        .byte   -127, 0, 0
        .word   22, 0, 30
        .byte   -127, 0, 0
        .word   27, 0, 30
        .byte   127, 0, 0
        .word   27, 13, 18
        .byte   127, 0, 0
        .word   27, 13, 30
        .byte   127, 0, 0
        .word   27, 0, 18
        .byte   127, 0, 0
        .word   22, 0, 30
        .byte   0, -127, 0
        .word   27, 0, 18
        .byte   0, -127, 0
        .word   27, 0, 30
        .byte   0, -127, 0
        .word   22, 0, 18
        .byte   0, -127, 0
        .word   22, 13, 18
        .byte   0, 127, 0
        .word   27, 13, 30
        .byte   0, 127, 0
        .word   27, 13, 18
        .byte   0, 127, 0
        .word   22, 13, 30
        .byte   0, 127, 0
        .word   22, 0, 18
        .byte   0, 0, -127
        .word   27, 13, 18
        .byte   0, 0, -127
        .word   27, 0, 18
        .byte   0, 0, -127
        .word   22, 13, 18
        .byte   0, 0, -127
        .word   22, 13, 30
        .byte   0, 0, 127
        .word   27, 0, 30
        .byte   0, 0, 127
        .word   27, 13, 30
        .byte   0, 0, 127
        .word   22, 0, 30
        .byte   0, 0, 127
        .word   5, 12, 36
        .byte   -127, 0, 0
        .word   5, 17, 38
        .byte   -127, 0, 0
        .word   5, 17, 36
        .byte   -127, 0, 0
        .word   5, 12, 38
        .byte   -127, 0, 0
        .word   13, 12, 38
        .byte   127, 0, 0
        .word   13, 17, 36
        .byte   127, 0, 0
        .word   13, 17, 38
        .byte   127, 0, 0
        .word   13, 12, 36
        .byte   127, 0, 0
        .word   5, 12, 38
        .byte   0, -127, 0
        .word   13, 12, 36
        .byte   0, -127, 0
        .word   13, 12, 38
        .byte   0, -127, 0
        .word   5, 12, 36
        .byte   0, -127, 0
        .word   5, 17, 36
        .byte   0, 127, 0
        .word   13, 17, 38
        .byte   0, 127, 0
        .word   13, 17, 36
        .byte   0, 127, 0
        .word   5, 17, 38
        .byte   0, 127, 0
        .word   5, 12, 36
        .byte   0, 0, -127
        .word   13, 17, 36
        .byte   0, 0, -127
        .word   13, 12, 36
        .byte   0, 0, -127
        .word   5, 17, 36
        .byte   0, 0, -127
        .word   5, 17, 38
        .byte   0, 0, 127
        .word   13, 12, 38
        .byte   0, 0, 127
        .word   13, 17, 38
        .byte   0, 0, 127
        .word   5, 12, 38
        .byte   0, 0, 127
car_tris:
        .word   0, 1, 2
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   24, 27, 25
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   28, 29, 30
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   28, 31, 29
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   32, 33, 34
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   32, 35, 33
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   36, 39, 37
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   40, 41, 42
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   40, 43, 41
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   44, 45, 46
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   44, 47, 45
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   48, 49, 50
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   48, 51, 49
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   52, 53, 54
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   52, 55, 53
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   56, 57, 58
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   56, 59, 57
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   60, 61, 62
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   60, 63, 61
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   64, 65, 66
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   64, 67, 65
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   68, 69, 70
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   68, 71, 69
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   72, 73, 74
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   72, 75, 73
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   76, 77, 78
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   76, 79, 77
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   80, 81, 82
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   80, 83, 81
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   84, 85, 86
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   84, 87, 85
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   88, 89, 90
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   88, 91, 89
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   92, 93, 94
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   92, 95, 93
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   96, 97, 98
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   96, 99, 97
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   100, 101, 102
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   100, 103, 101
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   104, 105, 106
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   104, 107, 105
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   108, 109, 110
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   108, 111, 109
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   112, 113, 114
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   112, 115, 113
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   116, 117, 118
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   116, 119, 117
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   120, 121, 122
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   120, 123, 121
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   124, 125, 126
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   124, 127, 125
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   128, 129, 130
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   128, 131, 129
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   132, 133, 134
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   132, 135, 133
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   136, 137, 138
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   136, 139, 137
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   140, 141, 142
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   140, 143, 141
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   144, 145, 146
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   144, 147, 145
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   148, 149, 150
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   148, 151, 149
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   152, 153, 154
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   152, 155, 153
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   156, 157, 158
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   156, 159, 157
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   160, 161, 162
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   160, 163, 161
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   164, 165, 166
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   164, 167, 165
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   168, 169, 170
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   168, 171, 169
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   172, 173, 174
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   172, 175, 173
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   176, 177, 178
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   176, 179, 177
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   180, 181, 182
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   180, 183, 181
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   184, 185, 186
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   184, 187, 185
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   188, 189, 190
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   188, 191, 189
        .byte   3, 0, 0, 0, 0, 0, 0
; traffic: generated by tools/gen_mesh.py from tools/gen_models.py traffic
; 192 vertices (x, y, z, nx, ny, nz), 96 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
traffic_nv = 192
traffic_nt = 96
traffic_verts:
        .word   -22, 6, -36
        .byte   -127, 0, 0
        .word   -22, 20, 36
        .byte   -127, 0, 0
        .word   -22, 20, -36
        .byte   -127, 0, 0
        .word   -22, 6, 36
        .byte   -127, 0, 0
        .word   22, 6, 36
        .byte   127, 0, 0
        .word   22, 20, -36
        .byte   127, 0, 0
        .word   22, 20, 36
        .byte   127, 0, 0
        .word   22, 6, -36
        .byte   127, 0, 0
        .word   -22, 6, 36
        .byte   0, -127, 0
        .word   22, 6, -36
        .byte   0, -127, 0
        .word   22, 6, 36
        .byte   0, -127, 0
        .word   -22, 6, -36
        .byte   0, -127, 0
        .word   -22, 20, -36
        .byte   0, 127, 0
        .word   22, 20, 36
        .byte   0, 127, 0
        .word   22, 20, -36
        .byte   0, 127, 0
        .word   -22, 20, 36
        .byte   0, 127, 0
        .word   -22, 6, -36
        .byte   0, 0, -127
        .word   22, 20, -36
        .byte   0, 0, -127
        .word   22, 6, -36
        .byte   0, 0, -127
        .word   -22, 20, -36
        .byte   0, 0, -127
        .word   -22, 20, 36
        .byte   0, 0, 127
        .word   22, 6, 36
        .byte   0, 0, 127
        .word   22, 20, 36
        .byte   0, 0, 127
        .word   -22, 6, 36
        .byte   0, 0, 127
        .word   -18, 20, -18
        .byte   -127, 0, 0
        .word   -18, 32, 14
        .byte   -127, 0, 0
        .word   -18, 32, -18
        .byte   -127, 0, 0
        .word   -18, 20, 14
        .byte   -127, 0, 0
        .word   18, 20, 14
        .byte   127, 0, 0
        .word   18, 32, -18
        .byte   127, 0, 0
        .word   18, 32, 14
        .byte   127, 0, 0
        .word   18, 20, -18
        .byte   127, 0, 0
        .word   -18, 20, 14
        .byte   0, -127, 0
        .word   18, 20, -18
        .byte   0, -127, 0
        .word   18, 20, 14
        .byte   0, -127, 0
        .word   -18, 20, -18
        .byte   0, -127, 0
        .word   -18, 32, -18
        .byte   0, 127, 0
        .word   18, 32, 14
        .byte   0, 127, 0
        .word   18, 32, -18
        .byte   0, 127, 0
        .word   -18, 32, 14
        .byte   0, 127, 0
        .word   -18, 20, -18
        .byte   0, 0, -127
        .word   18, 32, -18
        .byte   0, 0, -127
        .word   18, 20, -18
        .byte   0, 0, -127
        .word   -18, 32, -18
        .byte   0, 0, -127
        .word   -18, 32, 14
        .byte   0, 0, 127
        .word   18, 20, 14
        .byte   0, 0, 127
        .word   18, 32, 14
        .byte   0, 0, 127
        .word   -18, 20, 14
        .byte   0, 0, 127
        .word   -27, 0, -30
        .byte   -127, 0, 0
        .word   -27, 13, -18
        .byte   -127, 0, 0
        .word   -27, 13, -30
        .byte   -127, 0, 0
        .word   -27, 0, -18
        .byte   -127, 0, 0
        .word   -22, 0, -18
        .byte   127, 0, 0
        .word   -22, 13, -30
        .byte   127, 0, 0
        .word   -22, 13, -18
        .byte   127, 0, 0
        .word   -22, 0, -30
        .byte   127, 0, 0
        .word   -27, 0, -18
        .byte   0, -127, 0
        .word   -22, 0, -30
        .byte   0, -127, 0
        .word   -22, 0, -18
        .byte   0, -127, 0
        .word   -27, 0, -30
        .byte   0, -127, 0
        .word   -27, 13, -30
        .byte   0, 127, 0
        .word   -22, 13, -18
        .byte   0, 127, 0
        .word   -22, 13, -30
        .byte   0, 127, 0
        .word   -27, 13, -18
        .byte   0, 127, 0
        .word   -27, 0, -30
        .byte   0, 0, -127
        .word   -22, 13, -30
        .byte   0, 0, -127
        .word   -22, 0, -30
        .byte   0, 0, -127
        .word   -27, 13, -30
        .byte   0, 0, -127
        .word   -27, 13, -18
        .byte   0, 0, 127
        .word   -22, 0, -18
        .byte   0, 0, 127
        .word   -22, 13, -18
        .byte   0, 0, 127
        .word   -27, 0, -18
        .byte   0, 0, 127
        .word   -27, 0, 18
        .byte   -127, 0, 0
        .word   -27, 13, 30
        .byte   -127, 0, 0
        .word   -27, 13, 18
        .byte   -127, 0, 0
        .word   -27, 0, 30
        .byte   -127, 0, 0
        .word   -22, 0, 30
        .byte   127, 0, 0
        .word   -22, 13, 18
        .byte   127, 0, 0
        .word   -22, 13, 30
        .byte   127, 0, 0
        .word   -22, 0, 18
        .byte   127, 0, 0
        .word   -27, 0, 30
        .byte   0, -127, 0
        .word   -22, 0, 18
        .byte   0, -127, 0
        .word   -22, 0, 30
        .byte   0, -127, 0
        .word   -27, 0, 18
        .byte   0, -127, 0
        .word   -27, 13, 18
        .byte   0, 127, 0
        .word   -22, 13, 30
        .byte   0, 127, 0
        .word   -22, 13, 18
        .byte   0, 127, 0
        .word   -27, 13, 30
        .byte   0, 127, 0
        .word   -27, 0, 18
        .byte   0, 0, -127
        .word   -22, 13, 18
        .byte   0, 0, -127
        .word   -22, 0, 18
        .byte   0, 0, -127
        .word   -27, 13, 18
        .byte   0, 0, -127
        .word   -27, 13, 30
        .byte   0, 0, 127
        .word   -22, 0, 30
        .byte   0, 0, 127
        .word   -22, 13, 30
        .byte   0, 0, 127
        .word   -27, 0, 30
        .byte   0, 0, 127
        .word   -13, 12, 36
        .byte   -127, 0, 0
        .word   -13, 17, 38
        .byte   -127, 0, 0
        .word   -13, 17, 36
        .byte   -127, 0, 0
        .word   -13, 12, 38
        .byte   -127, 0, 0
        .word   -5, 12, 38
        .byte   127, 0, 0
        .word   -5, 17, 36
        .byte   127, 0, 0
        .word   -5, 17, 38
        .byte   127, 0, 0
        .word   -5, 12, 36
        .byte   127, 0, 0
        .word   -13, 12, 38
        .byte   0, -127, 0
        .word   -5, 12, 36
        .byte   0, -127, 0
        .word   -5, 12, 38
        .byte   0, -127, 0
        .word   -13, 12, 36
        .byte   0, -127, 0
        .word   -13, 17, 36
        .byte   0, 127, 0
        .word   -5, 17, 38
        .byte   0, 127, 0
        .word   -5, 17, 36
        .byte   0, 127, 0
        .word   -13, 17, 38
        .byte   0, 127, 0
        .word   -13, 12, 36
        .byte   0, 0, -127
        .word   -5, 17, 36
        .byte   0, 0, -127
        .word   -5, 12, 36
        .byte   0, 0, -127
        .word   -13, 17, 36
        .byte   0, 0, -127
        .word   -13, 17, 38
        .byte   0, 0, 127
        .word   -5, 12, 38
        .byte   0, 0, 127
        .word   -5, 17, 38
        .byte   0, 0, 127
        .word   -13, 12, 38
        .byte   0, 0, 127
        .word   22, 0, -30
        .byte   -127, 0, 0
        .word   22, 13, -18
        .byte   -127, 0, 0
        .word   22, 13, -30
        .byte   -127, 0, 0
        .word   22, 0, -18
        .byte   -127, 0, 0
        .word   27, 0, -18
        .byte   127, 0, 0
        .word   27, 13, -30
        .byte   127, 0, 0
        .word   27, 13, -18
        .byte   127, 0, 0
        .word   27, 0, -30
        .byte   127, 0, 0
        .word   22, 0, -18
        .byte   0, -127, 0
        .word   27, 0, -30
        .byte   0, -127, 0
        .word   27, 0, -18
        .byte   0, -127, 0
        .word   22, 0, -30
        .byte   0, -127, 0
        .word   22, 13, -30
        .byte   0, 127, 0
        .word   27, 13, -18
        .byte   0, 127, 0
        .word   27, 13, -30
        .byte   0, 127, 0
        .word   22, 13, -18
        .byte   0, 127, 0
        .word   22, 0, -30
        .byte   0, 0, -127
        .word   27, 13, -30
        .byte   0, 0, -127
        .word   27, 0, -30
        .byte   0, 0, -127
        .word   22, 13, -30
        .byte   0, 0, -127
        .word   22, 13, -18
        .byte   0, 0, 127
        .word   27, 0, -18
        .byte   0, 0, 127
        .word   27, 13, -18
        .byte   0, 0, 127
        .word   22, 0, -18
        .byte   0, 0, 127
        .word   22, 0, 18
        .byte   -127, 0, 0
        .word   22, 13, 30
        .byte   -127, 0, 0
        .word   22, 13, 18
        .byte   -127, 0, 0
        .word   22, 0, 30
        .byte   -127, 0, 0
        .word   27, 0, 30
        .byte   127, 0, 0
        .word   27, 13, 18
        .byte   127, 0, 0
        .word   27, 13, 30
        .byte   127, 0, 0
        .word   27, 0, 18
        .byte   127, 0, 0
        .word   22, 0, 30
        .byte   0, -127, 0
        .word   27, 0, 18
        .byte   0, -127, 0
        .word   27, 0, 30
        .byte   0, -127, 0
        .word   22, 0, 18
        .byte   0, -127, 0
        .word   22, 13, 18
        .byte   0, 127, 0
        .word   27, 13, 30
        .byte   0, 127, 0
        .word   27, 13, 18
        .byte   0, 127, 0
        .word   22, 13, 30
        .byte   0, 127, 0
        .word   22, 0, 18
        .byte   0, 0, -127
        .word   27, 13, 18
        .byte   0, 0, -127
        .word   27, 0, 18
        .byte   0, 0, -127
        .word   22, 13, 18
        .byte   0, 0, -127
        .word   22, 13, 30
        .byte   0, 0, 127
        .word   27, 0, 30
        .byte   0, 0, 127
        .word   27, 13, 30
        .byte   0, 0, 127
        .word   22, 0, 30
        .byte   0, 0, 127
        .word   5, 12, 36
        .byte   -127, 0, 0
        .word   5, 17, 38
        .byte   -127, 0, 0
        .word   5, 17, 36
        .byte   -127, 0, 0
        .word   5, 12, 38
        .byte   -127, 0, 0
        .word   13, 12, 38
        .byte   127, 0, 0
        .word   13, 17, 36
        .byte   127, 0, 0
        .word   13, 17, 38
        .byte   127, 0, 0
        .word   13, 12, 36
        .byte   127, 0, 0
        .word   5, 12, 38
        .byte   0, -127, 0
        .word   13, 12, 36
        .byte   0, -127, 0
        .word   13, 12, 38
        .byte   0, -127, 0
        .word   5, 12, 36
        .byte   0, -127, 0
        .word   5, 17, 36
        .byte   0, 127, 0
        .word   13, 17, 38
        .byte   0, 127, 0
        .word   13, 17, 36
        .byte   0, 127, 0
        .word   5, 17, 38
        .byte   0, 127, 0
        .word   5, 12, 36
        .byte   0, 0, -127
        .word   13, 17, 36
        .byte   0, 0, -127
        .word   13, 12, 36
        .byte   0, 0, -127
        .word   5, 17, 36
        .byte   0, 0, -127
        .word   5, 17, 38
        .byte   0, 0, 127
        .word   13, 12, 38
        .byte   0, 0, 127
        .word   13, 17, 38
        .byte   0, 0, 127
        .word   5, 12, 38
        .byte   0, 0, 127
traffic_tris:
        .word   0, 1, 2
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   24, 27, 25
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   28, 29, 30
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   28, 31, 29
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   32, 33, 34
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   32, 35, 33
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   36, 39, 37
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   40, 41, 42
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   40, 43, 41
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   44, 45, 46
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   44, 47, 45
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   48, 49, 50
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   48, 51, 49
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   52, 53, 54
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   52, 55, 53
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   56, 57, 58
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   56, 59, 57
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   60, 61, 62
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   60, 63, 61
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   64, 65, 66
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   64, 67, 65
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   68, 69, 70
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   68, 71, 69
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   72, 73, 74
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   72, 75, 73
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   76, 77, 78
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   76, 79, 77
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   80, 81, 82
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   80, 83, 81
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   84, 85, 86
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   84, 87, 85
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   88, 89, 90
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   88, 91, 89
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   92, 93, 94
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   92, 95, 93
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   96, 97, 98
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   96, 99, 97
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   100, 101, 102
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   100, 103, 101
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   104, 105, 106
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   104, 107, 105
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   108, 109, 110
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   108, 111, 109
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   112, 113, 114
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   112, 115, 113
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   116, 117, 118
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   116, 119, 117
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   120, 121, 122
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   120, 123, 121
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   124, 125, 126
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   124, 127, 125
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   128, 129, 130
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   128, 131, 129
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   132, 133, 134
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   132, 135, 133
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   136, 137, 138
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   136, 139, 137
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   140, 141, 142
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   140, 143, 141
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   144, 145, 146
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   144, 147, 145
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   148, 149, 150
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   148, 151, 149
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   152, 153, 154
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   152, 155, 153
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   156, 157, 158
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   156, 159, 157
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   160, 161, 162
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   160, 163, 161
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   164, 165, 166
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   164, 167, 165
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   168, 169, 170
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   168, 171, 169
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   172, 173, 174
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   172, 175, 173
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   176, 177, 178
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   176, 179, 177
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   180, 181, 182
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   180, 183, 181
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   184, 185, 186
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   184, 187, 185
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   188, 189, 190
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   188, 191, 189
        .byte   3, 0, 0, 0, 0, 0, 0
; cone: generated by tools/gen_mesh.py from tools/gen_models.py cone
; 48 vertices (x, y, z, nx, ny, nz), 22 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
cone_nv = 48
cone_nt = 22
cone_verts:
        .word   -14, 0, -14
        .byte   -127, 0, 0
        .word   -14, 3, 14
        .byte   -127, 0, 0
        .word   -14, 3, -14
        .byte   -127, 0, 0
        .word   -14, 0, 14
        .byte   -127, 0, 0
        .word   14, 0, 14
        .byte   127, 0, 0
        .word   14, 3, -14
        .byte   127, 0, 0
        .word   14, 3, 14
        .byte   127, 0, 0
        .word   14, 0, -14
        .byte   127, 0, 0
        .word   -14, 0, 14
        .byte   0, -127, 0
        .word   14, 0, -14
        .byte   0, -127, 0
        .word   14, 0, 14
        .byte   0, -127, 0
        .word   -14, 0, -14
        .byte   0, -127, 0
        .word   -14, 3, -14
        .byte   0, 127, 0
        .word   14, 3, 14
        .byte   0, 127, 0
        .word   14, 3, -14
        .byte   0, 127, 0
        .word   -14, 3, 14
        .byte   0, 127, 0
        .word   -14, 0, -14
        .byte   0, 0, -127
        .word   14, 3, -14
        .byte   0, 0, -127
        .word   14, 0, -14
        .byte   0, 0, -127
        .word   -14, 3, -14
        .byte   0, 0, -127
        .word   -14, 3, 14
        .byte   0, 0, 127
        .word   14, 0, 14
        .byte   0, 0, 127
        .word   14, 3, 14
        .byte   0, 0, 127
        .word   -14, 0, 14
        .byte   0, 0, 127
        .word   11, 3, 0
        .byte   106, 35, 61
        .word   0, 36, 0
        .byte   106, 35, 61
        .word   6, 3, 10
        .byte   106, 35, 61
        .word   6, 3, 10
        .byte   0, 35, 122
        .word   0, 36, 0
        .byte   0, 35, 122
        .word   -6, 3, 10
        .byte   0, 35, 122
        .word   -6, 3, 10
        .byte   -106, 35, 61
        .word   0, 36, 0
        .byte   -106, 35, 61
        .word   -11, 3, 0
        .byte   -106, 35, 61
        .word   -11, 3, 0
        .byte   -106, 35, -61
        .word   0, 36, 0
        .byte   -106, 35, -61
        .word   -6, 3, -10
        .byte   -106, 35, -61
        .word   -6, 3, -10
        .byte   0, 35, -122
        .word   0, 36, 0
        .byte   0, 35, -122
        .word   6, 3, -10
        .byte   0, 35, -122
        .word   6, 3, -10
        .byte   106, 35, -61
        .word   0, 36, 0
        .byte   106, 35, -61
        .word   11, 3, 0
        .byte   106, 35, -61
        .word   6, 3, -10
        .byte   0, -127, 0
        .word   -11, 3, 0
        .byte   0, -127, 0
        .word   -6, 3, -10
        .byte   0, -127, 0
        .word   -6, 3, 10
        .byte   0, -127, 0
        .word   6, 3, 10
        .byte   0, -127, 0
        .word   11, 3, 0
        .byte   0, -127, 0
cone_tris:
        .word   0, 1, 2
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   39, 40, 41
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   42, 43, 44
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   42, 45, 43
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   42, 46, 45
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   42, 47, 46
        .byte   6, 0, 0, 0, 0, 0, 0
; crate: generated by tools/gen_mesh.py from tools/gen_models.py crate
; 48 vertices (x, y, z, nx, ny, nz), 24 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
crate_nv = 48
crate_nt = 24
crate_verts:
        .word   -24, 0, -20
        .byte   -127, 0, 0
        .word   -24, 36, 20
        .byte   -127, 0, 0
        .word   -24, 36, -20
        .byte   -127, 0, 0
        .word   -24, 0, 20
        .byte   -127, 0, 0
        .word   24, 0, 20
        .byte   127, 0, 0
        .word   24, 36, -20
        .byte   127, 0, 0
        .word   24, 36, 20
        .byte   127, 0, 0
        .word   24, 0, -20
        .byte   127, 0, 0
        .word   -24, 0, 20
        .byte   0, -127, 0
        .word   24, 0, -20
        .byte   0, -127, 0
        .word   24, 0, 20
        .byte   0, -127, 0
        .word   -24, 0, -20
        .byte   0, -127, 0
        .word   -24, 36, -20
        .byte   0, 127, 0
        .word   24, 36, 20
        .byte   0, 127, 0
        .word   24, 36, -20
        .byte   0, 127, 0
        .word   -24, 36, 20
        .byte   0, 127, 0
        .word   -24, 0, -20
        .byte   0, 0, -127
        .word   24, 36, -20
        .byte   0, 0, -127
        .word   24, 0, -20
        .byte   0, 0, -127
        .word   -24, 36, -20
        .byte   0, 0, -127
        .word   -24, 36, 20
        .byte   0, 0, 127
        .word   24, 0, 20
        .byte   0, 0, 127
        .word   24, 36, 20
        .byte   0, 0, 127
        .word   -24, 0, 20
        .byte   0, 0, 127
        .word   -25, 16, -21
        .byte   -127, 0, 0
        .word   -25, 20, 21
        .byte   -127, 0, 0
        .word   -25, 20, -21
        .byte   -127, 0, 0
        .word   -25, 16, 21
        .byte   -127, 0, 0
        .word   25, 16, 21
        .byte   127, 0, 0
        .word   25, 20, -21
        .byte   127, 0, 0
        .word   25, 20, 21
        .byte   127, 0, 0
        .word   25, 16, -21
        .byte   127, 0, 0
        .word   -25, 16, 21
        .byte   0, -127, 0
        .word   25, 16, -21
        .byte   0, -127, 0
        .word   25, 16, 21
        .byte   0, -127, 0
        .word   -25, 16, -21
        .byte   0, -127, 0
        .word   -25, 20, -21
        .byte   0, 127, 0
        .word   25, 20, 21
        .byte   0, 127, 0
        .word   25, 20, -21
        .byte   0, 127, 0
        .word   -25, 20, 21
        .byte   0, 127, 0
        .word   -25, 16, -21
        .byte   0, 0, -127
        .word   25, 20, -21
        .byte   0, 0, -127
        .word   25, 16, -21
        .byte   0, 0, -127
        .word   -25, 20, -21
        .byte   0, 0, -127
        .word   -25, 20, 21
        .byte   0, 0, 127
        .word   25, 16, 21
        .byte   0, 0, 127
        .word   25, 20, 21
        .byte   0, 0, 127
        .word   -25, 16, 21
        .byte   0, 0, 127
crate_tris:
        .word   0, 1, 2
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   24, 27, 25
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   28, 29, 30
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   28, 31, 29
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   32, 33, 34
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   32, 35, 33
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   36, 39, 37
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   40, 41, 42
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   40, 43, 41
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   44, 45, 46
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   44, 47, 45
        .byte   2, 0, 0, 0, 0, 0, 0
; tree: generated by tools/gen_mesh.py from tools/gen_models.py tree
; 72 vertices (x, y, z, nx, ny, nz), 32 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
tree_nv = 72
tree_nt = 32
tree_verts:
        .word   -4, 0, -4
        .byte   -127, 0, 0
        .word   -4, 22, 4
        .byte   -127, 0, 0
        .word   -4, 22, -4
        .byte   -127, 0, 0
        .word   -4, 0, 4
        .byte   -127, 0, 0
        .word   4, 0, 4
        .byte   127, 0, 0
        .word   4, 22, -4
        .byte   127, 0, 0
        .word   4, 22, 4
        .byte   127, 0, 0
        .word   4, 0, -4
        .byte   127, 0, 0
        .word   -4, 0, 4
        .byte   0, -127, 0
        .word   4, 0, -4
        .byte   0, -127, 0
        .word   4, 0, 4
        .byte   0, -127, 0
        .word   -4, 0, -4
        .byte   0, -127, 0
        .word   -4, 22, -4
        .byte   0, 127, 0
        .word   4, 22, 4
        .byte   0, 127, 0
        .word   4, 22, -4
        .byte   0, 127, 0
        .word   -4, 22, 4
        .byte   0, 127, 0
        .word   -4, 0, -4
        .byte   0, 0, -127
        .word   4, 22, -4
        .byte   0, 0, -127
        .word   4, 0, -4
        .byte   0, 0, -127
        .word   -4, 22, -4
        .byte   0, 0, -127
        .word   -4, 22, 4
        .byte   0, 0, 127
        .word   4, 0, 4
        .byte   0, 0, 127
        .word   4, 22, 4
        .byte   0, 0, 127
        .word   -4, 0, 4
        .byte   0, 0, 127
        .word   24, 16, 0
        .byte   95, 64, 55
        .word   0, 52, 0
        .byte   95, 64, 55
        .word   12, 16, 21
        .byte   95, 64, 55
        .word   12, 16, 21
        .byte   0, 63, 110
        .word   0, 52, 0
        .byte   0, 63, 110
        .word   -12, 16, 21
        .byte   0, 63, 110
        .word   -12, 16, 21
        .byte   -95, 64, 55
        .word   0, 52, 0
        .byte   -95, 64, 55
        .word   -24, 16, 0
        .byte   -95, 64, 55
        .word   -24, 16, 0
        .byte   -95, 64, -55
        .word   0, 52, 0
        .byte   -95, 64, -55
        .word   -12, 16, -21
        .byte   -95, 64, -55
        .word   -12, 16, -21
        .byte   0, 63, -110
        .word   0, 52, 0
        .byte   0, 63, -110
        .word   12, 16, -21
        .byte   0, 63, -110
        .word   12, 16, -21
        .byte   95, 64, -55
        .word   0, 52, 0
        .byte   95, 64, -55
        .word   24, 16, 0
        .byte   95, 64, -55
        .word   12, 16, -21
        .byte   0, -127, 0
        .word   -24, 16, 0
        .byte   0, -127, 0
        .word   -12, 16, -21
        .byte   0, -127, 0
        .word   -12, 16, 21
        .byte   0, -127, 0
        .word   12, 16, 21
        .byte   0, -127, 0
        .word   24, 16, 0
        .byte   0, -127, 0
        .word   15, 40, 8
        .byte   62, 46, 101
        .word   0, 78, 0
        .byte   62, 46, 101
        .word   0, 40, 17
        .byte   62, 46, 101
        .word   0, 40, 17
        .byte   -57, 46, 104
        .word   0, 78, 0
        .byte   -57, 46, 104
        .word   -15, 40, 9
        .byte   -57, 46, 104
        .word   -15, 40, 9
        .byte   -118, 46, 3
        .word   0, 78, 0
        .byte   -118, 46, 3
        .word   -15, 40, -8
        .byte   -118, 46, 3
        .word   -15, 40, -8
        .byte   -62, 46, -101
        .word   0, 78, 0
        .byte   -62, 46, -101
        .word   0, 40, -17
        .byte   -62, 46, -101
        .word   0, 40, -17
        .byte   57, 46, -104
        .word   0, 78, 0
        .byte   57, 46, -104
        .word   15, 40, -9
        .byte   57, 46, -104
        .word   15, 40, -9
        .byte   118, 46, -3
        .word   0, 78, 0
        .byte   118, 46, -3
        .word   15, 40, 8
        .byte   118, 46, -3
        .word   15, 40, -9
        .byte   0, -127, 0
        .word   -15, 40, -8
        .byte   0, -127, 0
        .word   0, 40, -17
        .byte   0, -127, 0
        .word   -15, 40, 9
        .byte   0, -127, 0
        .word   0, 40, 17
        .byte   0, -127, 0
        .word   15, 40, 8
        .byte   0, -127, 0
tree_tris:
        .word   0, 1, 2
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   8, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   39, 40, 41
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   42, 43, 44
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   42, 45, 43
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   42, 46, 45
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   42, 47, 46
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   48, 49, 50
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   51, 52, 53
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   54, 55, 56
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   57, 58, 59
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   60, 61, 62
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   63, 64, 65
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   66, 67, 68
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   66, 69, 67
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   66, 70, 69
        .byte   9, 0, 0, 0, 0, 0, 0
        .word   66, 71, 70
        .byte   9, 0, 0, 0, 0, 0, 0
; coin: generated by tools/gen_mesh.py from tools/gen_models.py coin
; 48 vertices (x, y, z, nx, ny, nz), 28 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
coin_nv = 48
coin_nt = 28
coin_verts:
        .word   11, 5, 2
        .byte   90, 90, 0
        .word   5, 11, -2
        .byte   90, 90, 0
        .word   5, 11, 2
        .byte   90, 90, 0
        .word   11, 5, -2
        .byte   90, 90, 0
        .word   5, 11, 2
        .byte   0, 127, 0
        .word   -5, 11, -2
        .byte   0, 127, 0
        .word   -5, 11, 2
        .byte   0, 127, 0
        .word   5, 11, -2
        .byte   0, 127, 0
        .word   -5, 11, 2
        .byte   -90, 90, 0
        .word   -11, 5, -2
        .byte   -90, 90, 0
        .word   -11, 5, 2
        .byte   -90, 90, 0
        .word   -5, 11, -2
        .byte   -90, 90, 0
        .word   -11, 5, 2
        .byte   -127, 0, 0
        .word   -11, -5, -2
        .byte   -127, 0, 0
        .word   -11, -5, 2
        .byte   -127, 0, 0
        .word   -11, 5, -2
        .byte   -127, 0, 0
        .word   -11, -5, 2
        .byte   -90, -90, 0
        .word   -5, -11, -2
        .byte   -90, -90, 0
        .word   -5, -11, 2
        .byte   -90, -90, 0
        .word   -11, -5, -2
        .byte   -90, -90, 0
        .word   -5, -11, 2
        .byte   0, -127, 0
        .word   5, -11, -2
        .byte   0, -127, 0
        .word   5, -11, 2
        .byte   0, -127, 0
        .word   -5, -11, -2
        .byte   0, -127, 0
        .word   5, -11, 2
        .byte   90, -90, 0
        .word   11, -5, -2
        .byte   90, -90, 0
        .word   11, -5, 2
        .byte   90, -90, 0
        .word   5, -11, -2
        .byte   90, -90, 0
        .word   11, -5, 2
        .byte   127, 0, 0
        .word   11, 5, -2
        .byte   127, 0, 0
        .word   11, 5, 2
        .byte   127, 0, 0
        .word   11, -5, -2
        .byte   127, 0, 0
        .word   11, 5, -2
        .byte   0, 0, -127
        .word   -5, 11, -2
        .byte   0, 0, -127
        .word   5, 11, -2
        .byte   0, 0, -127
        .word   -11, 5, -2
        .byte   0, 0, -127
        .word   -11, -5, -2
        .byte   0, 0, -127
        .word   -5, -11, -2
        .byte   0, 0, -127
        .word   5, -11, -2
        .byte   0, 0, -127
        .word   11, -5, -2
        .byte   0, 0, -127
        .word   11, -5, 2
        .byte   0, 0, 127
        .word   -5, -11, 2
        .byte   0, 0, 127
        .word   5, -11, 2
        .byte   0, 0, 127
        .word   -11, -5, 2
        .byte   0, 0, 127
        .word   -11, 5, 2
        .byte   0, 0, 127
        .word   -5, 11, 2
        .byte   0, 0, 127
        .word   5, 11, 2
        .byte   0, 0, 127
        .word   11, 5, 2
        .byte   0, 0, 127
coin_tris:
        .word   0, 1, 2
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   24, 27, 25
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   28, 29, 30
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   28, 31, 29
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 33, 34
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 35, 33
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 36, 35
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 37, 36
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 38, 37
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   32, 39, 38
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 41, 42
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 43, 41
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 44, 43
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 45, 44
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 46, 45
        .byte   10, 0, 0, 0, 0, 0, 0
        .word   40, 47, 46
        .byte   10, 0, 0, 0, 0, 0, 0
; road: generated by tools/gen_mesh.py from tools/gen_models.py road
; 4 vertices (x, y, z, nx, ny, nz), 2 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
road_nv = 4
road_nt = 2
road_verts:
        .word   -120, 0, -200
        .byte   0, 127, 0
        .word   120, 0, 200
        .byte   0, 127, 0
        .word   120, 0, -200
        .byte   0, 127, 0
        .word   -120, 0, 200
        .byte   0, 127, 0
road_tris:
        .word   0, 1, 2
        .byte   11, 0, 16, 48, 208, 48, 16
        .word   0, 3, 1
        .byte   11, 0, 16, 0, 208, 48, 208
; ground: generated by tools/gen_mesh.py from tools/gen_models.py ground
; 4 vertices (x, y, z, nx, ny, nz), 2 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
ground_nv = 4
ground_nt = 2
ground_verts:
        .word   -3000, 0, -400
        .byte   0, 127, 0
        .word   3000, 0, 4000
        .byte   0, 127, 0
        .word   3000, 0, -400
        .byte   0, 127, 0
        .word   -3000, 0, 4000
        .byte   0, 127, 0
ground_tris:
        .word   0, 1, 2
        .byte   12, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   12, 0, 0, 0, 0, 0, 0
