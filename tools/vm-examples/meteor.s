; METEOR: a ship in 3D space and rocks flying at it. Arrows, W A S D or the stick move the
; ship, Space (or the stick button) fires. Each rock shot is 10 points; a rock that hits
; the ship takes one of its three shields. More rocks, faster, as the score grows; the best
; score is kept in the save area. Nobody playing: the ship flies and shoots by itself
; (DEMO) until a key or the stick takes over. Esc: quit.
; Rocks, lasers and explosions are a pool of 3D objects; a hit rock becomes an explosion
; mesh that grows for a moment. The stars are dots on the bitmap layer behind the 3D layer.
; Models: tools/gen_models.py (ship, rock, laser, boom).
;   python3 tools/hzasm.py tools/vm-examples/meteor.s
;   build-sim/hzsim tools/vm-examples/meteor.hzp

        .title  "METEOR"

LAYERS_BMP_TEXT_3D = 0x19
VISIBLE    = 0x80
FLAT       = 0
UNLIT      = 0x80
REC        = 17
O_MESH     = 1
O_FLAGS    = 2
O_X        = 3
O_Y        = 5
O_Z        = 7
O_YAW      = 9
O_PITCH    = 11
O_ROLL     = 13
O_SCALE    = 15
SHIP       = 0              ; object ids
LASER0     = 1              ; 6 lasers
LASERS     = 6
ROCK0      = 7              ; 10 rocks
ROCKS      = 10
NOBJ       = 17
M_SHIP     = 0
M_ROCK     = 1
M_LASER    = 2
M_BOOM     = 3
X_MAX      = 120            ; how far the ship goes
Y_MAX      = 75
FAR        = 1900
LASER_V    = 40
SHIELDS    = 3
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_SPACE  = 0x2C
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
KEY_DOWN   = 0x51
KEY_UP     = 0x52
KEY_W      = 0x1A
KEY_A      = 0x04
KEY_S      = 0x16
KEY_D      = 0x07
SFX_OK     = 3
SFX_HIT    = 12
SFX_JUMP   = 6
LED_FLASH  = 3

start:  sys     GFX_INIT
        movi8   r0, 64          ; ramps 64..143
        movi    r1, ramps
        movi8   r2, 80
        sys     PALETTE
        call    stars
        movi    r4, materials   ; 8 materials
        movi8   r5, 8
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
        movi    r4, meshes      ; 4 meshes
        movi8   r5, 4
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
loaded: movi    r0, camera
        sys     G3D_CAMERA
        movi8   r0, LAYERS_BMP_TEXT_3D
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
        beq     fly
        call    autopilot
fly:    call    ship_move
        call    lasers
        call    rocks
        call    spawn
        call    show
        sys     FRAME
        lda     r0, [shields]
        cmpq    r0, 0
        bne     loop
        call    ship_lost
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

setup:  push    r4, r5
        movi8   r5, 0           ; every record: its id, hidden, at 0, scale 1
su_all: mov     r0, r5
        call    rec
        mov     r4, r0
        stb     r5, [r4]
        movi8   r0, M_ROCK
        stb     r0, [r4+O_MESH]
        movi8   r0, 0
        stb     r0, [r4+O_FLAGS]
        st      r0, [r4+O_X]
        st      r0, [r4+O_Y]
        st      r0, [r4+O_Z]
        st      r0, [r4+O_YAW]
        st      r0, [r4+O_PITCH]
        st      r0, [r4+O_ROLL]
        movi    r0, 256
        st      r0, [r4+O_SCALE]
        inc     r5
        cmpi8   r5, NOBJ
        bcs     su_all
        movi8   r0, M_SHIP
        stba    r0, [objs+O_MESH]
        movi8   r0, VISIBLE
        stba    r0, [objs+O_FLAGS]
        movi8   r0, LASER0      ; the lasers' mesh
        call    rec
        mov     r4, r0
        movi8   r5, LASERS
su_las: movi8   r0, M_LASER         ; twice as thick: easier to see
        stb     r0, [r4+O_MESH]
        movi    r0, 512
        st      r0, [r4+O_SCALE]
        addi    r4, REC
        dbnz    r5, su_las
        movi8   r0, 0
        sta     r0, [score]
        sta     r0, [ship_x]
        sta     r0, [ship_y]
        sta     r0, [cool]
        sta     r0, [blink]
        movi8   r0, 40
        sta     r0, [next_rock]
        movi8   r0, SHIELDS
        sta     r0, [shields]
        call    hud
        pop     r4, r5
        ret

; ---- each frame ----

; input: Esc; keys and the stick end the demo. The ship's push (move_x, move_y: -1..1 per
; key, the stick adds its own) and the trigger (fire) come from what is held now; a press
; also counts for 6 frames, for keyboards that can't hold keys.
input:  movi8   r0, 0
        sta     r0, [move_x]
        sta     r0, [move_y]
        sta     r0, [fire]
in_key: sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     in_held
        cmpi8   r1, KEY_ESCAPE
        bne     in_k2
        jmp     quit
in_k2:  call    take_over
        movi8   r2, 6
        movi    r3, t_fire
        cmpi8   r1, KEY_SPACE
        beq     in_t
        cmpi8   r1, KEY_ENTER
        beq     in_t
        movi    r3, t_left
        cmpi8   r1, KEY_LEFT
        beq     in_t
        cmpi8   r1, KEY_A
        beq     in_t
        movi    r3, t_right
        cmpi8   r1, KEY_RIGHT
        beq     in_t
        cmpi8   r1, KEY_D
        beq     in_t
        movi    r3, t_up
        cmpi8   r1, KEY_UP
        beq     in_t
        cmpi8   r1, KEY_W
        beq     in_t
        movi    r3, t_down
        cmpi8   r1, KEY_DOWN
        beq     in_t
        cmpi8   r1, KEY_S
        bne     in_key
in_t:   st      r2, [r3]
        bra     in_key
in_held:
        movi8   r0, KEY_LEFT
        movi8   r1, KEY_A
        movi    r2, t_left
        call    held
        neg     r0
        lda     r1, [move_x]
        add     r1, r0
        sta     r1, [move_x]
        movi8   r0, KEY_RIGHT
        movi8   r1, KEY_D
        movi    r2, t_right
        call    held
        lda     r1, [move_x]
        add     r1, r0
        sta     r1, [move_x]
        movi8   r0, KEY_UP
        movi8   r1, KEY_W
        movi    r2, t_up
        call    held
        lda     r1, [move_y]
        add     r1, r0
        sta     r1, [move_y]
        movi8   r0, KEY_DOWN
        movi8   r1, KEY_S
        movi    r2, t_down
        call    held
        neg     r0
        lda     r1, [move_y]
        add     r1, r0
        sta     r1, [move_y]
        movi8   r0, KEY_SPACE
        movi8   r1, KEY_ENTER
        movi    r2, t_fire
        call    held
        sta     r0, [fire]
        sys     STICK           ; x, y (up +) -1000..1000, buttons
        cmpq    r2, 0           ; the button fires
        beq     in_sx
        movi8   r3, 1
        sta     r3, [fire]
        call    take_over
in_sx:  push    r1
        call    stick_axis      ; r0 = -1, 0, 1 (with a dead zone)
        lda     r1, [move_x]
        add     r1, r0
        sta     r1, [move_x]
        pop     r0
        call    stick_axis
        lda     r1, [move_y]
        add     r1, r0
        sta     r1, [move_y]
        ret

; stick_axis: r0 = -1 below -300, 1 above 300, else 0 (and outside: the demo ends).
stick_axis:
        cmpi    r0, 300
        bgt     sa_pos
        cmpi    r0, -300
        blt     sa_neg
        movi8   r0, 0
        ret
sa_pos: movi8   r0, 1
        bra     sa_took
sa_neg: movi    r0, -1
sa_took:
        call    take_over
        ret

; held: r0 = 1 if key r0 or r1 is held, or the timer at r2 still runs (it counts down).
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

take_over:
        push    r0, r1, r2
        lda     r0, [demo]
        cmpq    r0, 0
        beq     to_out
        movi8   r0, 0
        sta     r0, [demo]
        call    hud
to_out: pop     r0, r1, r2
        ret

; ship_move: 5 units a frame each way, within the box; it banks as it goes sideways; the
; trigger fires a laser every 7 frames.
ship_move:
        push    r4
        lda     r0, [move_x]
        movi8   r1, 5
        mul     r0, r1
        mov     r4, r0
        lda     r1, [ship_x]
        add     r0, r1
        movi8   r1, X_MAX
        call    clamp
        sta     r0, [ship_x]
        sta     r0, [objs+O_X]
        lda     r0, [move_y]
        movi8   r1, 4
        mul     r0, r1
        lda     r1, [ship_y]
        add     r0, r1
        movi8   r1, Y_MAX
        call    clamp
        sta     r0, [ship_y]
        sta     r0, [objs+O_Y]
        lda     r0, [roll]      ; bank: roll eases towards -1200 x the push
        lda     r1, [move_x]
        movi    r2, -1200
        mul     r1, r2
        sub     r1, r0
        sarq    r1, 2
        add     r0, r1
        sta     r0, [roll]
        sta     r0, [objs+O_ROLL]
        lda     r0, [blink]     ; after a hit the ship blinks
        cmpq    r0, 0
        beq     sm_vis
        dec     r0
        sta     r0, [blink]
        andi    r0, 4
        movi8   r1, 0
        bne     sm_flags
sm_vis: movi8   r1, VISIBLE
sm_flags:
        stba    r1, [objs+O_FLAGS]
        lda     r0, [cool]
        cmpq    r0, 0
        beq     sm_fire
        dec     r0
        sta     r0, [cool]
        bra     sm_out
sm_fire:
        lda     r0, [fire]
        cmpq    r0, 0
        beq     sm_out
        call    shoot
sm_out: pop     r4
        ret

; clamp: r0 within -r1 .. r1.
clamp:  cmp     r0, r1
        ble     cl_lo
        mov     r0, r1
        ret
cl_lo:  neg     r1
        cmp     r0, r1
        bge     cl_out
        mov     r0, r1
cl_out: ret

; shoot: a laser from the ship's nose (if one is free).
shoot:  push    r4, r5
        movi8   r0, LASER0
        call    rec
        mov     r4, r0
        movi8   r5, LASERS
sh_find:
        ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     sh_found
        addi    r4, REC
        dbnz    r5, sh_find
        pop     r4, r5
        ret
sh_found:
        lda     r0, [ship_x]
        st      r0, [r4+O_X]
        lda     r0, [ship_y]
        st      r0, [r4+O_Y]
        movi8   r0, 50
        st      r0, [r4+O_Z]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        movi8   r0, 7
        sta     r0, [cool]
        movi8   r0, 0           ; pew: voice A, 1800 Hz, 25 ms
        movi    r1, 1800
        movi8   r2, 25
        sys     TONE
        pop     r4, r5
        ret

; lasers: forward; gone far away.
lasers: push    r4, r5
        movi8   r0, LASER0
        call    rec
        mov     r4, r0
        movi8   r5, LASERS
la_next:
        ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     la_skip
        ld      r0, [r4+O_Z]
        addi    r0, LASER_V
        st      r0, [r4+O_Z]
        cmpi    r0, FAR
        blt     la_skip
        movi8   r0, 0
        stb     r0, [r4+O_FLAGS]
la_skip:
        addi    r4, REC
        dbnz    r5, la_next
        pop     r4, r5
        ret

; rocks: each rock comes closer and turns, or (exploding) grows and fades; then the hits.
rocks:  push    r4, r5, r6
        movi8   r0, ROCK0
        call    rec
        mov     r4, r0
        movi8   r6, 0           ; the rock's number
ro_next:
        ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     ro_skip
        mov     r5, r6
        shlq    r5, 1
        addi    r5, boom_t
        ld      r0, [r5]        ; exploding?
        cmpq    r0, 0
        beq     ro_fly
        dec     r0
        st      r0, [r5]
        ld      r1, [r4+O_SCALE]
        addi    r1, 70
        st      r1, [r4+O_SCALE]
        cmpq    r0, 0
        bne     ro_skip
        stb     r0, [r4+O_FLAGS] ; done
        bra     ro_skip
ro_fly: mov     r5, r6
        shlq    r5, 1
        addi    r5, rock_v
        ld      r1, [r5]
        ld      r0, [r4+O_Z]
        sub     r0, r1
        st      r0, [r4+O_Z]
        cmpi    r0, -250
        bge     ro_turn
        movi8   r0, 0           ; it went past
        stb     r0, [r4+O_FLAGS]
        bra     ro_skip
ro_turn:
        ld      r0, [r4+O_YAW]
        addi    r0, 500
        add     r0, r6
        st      r0, [r4+O_YAW]
        ld      r0, [r4+O_PITCH]
        addi    r0, 300
        st      r0, [r4+O_PITCH]
        call    rock_hits       ; r4 = the rock, r6 its number
ro_skip:
        addi    r4, REC
        inc     r6
        cmpi8   r6, ROCKS
        bcs     ro_next
        pop     r4, r5, r6
        ret

; rock_hits: a laser in the rock: it explodes, 10 points. The rock at the ship: a shield.
rock_hits:
        push    r5, r7
        ld      r7, [r4+O_SCALE] ; r7 = the rock's radius: 30 x scale / 256
        movi8   r0, 30
        mul     r7, r0
        shrq    r7, 8
        movi8   r0, LASER0
        call    rec
        mov     r5, r0
        movi8   r3, LASERS
rh_laser:
        ldb     r0, [r5+O_FLAGS]
        cmpq    r0, 0
        beq     rh_lnext
        ld      r0, [r5+O_X]
        ld      r1, [r4+O_X]
        movi8   r2, 4
        call    near            ; |a - b| < r7 + r2
        cmpq    r0, 0
        beq     rh_lnext
        ld      r0, [r5+O_Y]
        ld      r1, [r4+O_Y]
        movi8   r2, 4
        call    near
        cmpq    r0, 0
        beq     rh_lnext
        ld      r0, [r5+O_Z]
        ld      r1, [r4+O_Z]
        movi8   r2, 30          ; lasers and rocks close in by 50 a frame
        call    near
        cmpq    r0, 0
        beq     rh_lnext
        movi8   r0, 0           ; a hit
        stb     r0, [r5+O_FLAGS]
        call    explode
        lda     r0, [score]
        addi    r0, 10
        sta     r0, [score]
        call    hud
        bra     rh_out
rh_lnext:
        addi    r5, REC
        dbnz    r3, rh_laser
        ld      r0, [r4+O_Z]    ; at the ship?
        cmpi    r0, -30
        blt     rh_out
        cmpi    r0, 40
        bgt     rh_out
        ld      r0, [r4+O_X]
        lda     r1, [ship_x]
        movi8   r2, 30
        call    near
        cmpq    r0, 0
        beq     rh_out
        ld      r0, [r4+O_Y]
        lda     r1, [ship_y]
        movi8   r2, 8
        call    near
        cmpq    r0, 0
        beq     rh_out
        call    explode
        lda     r0, [blink]     ; still blinking from the last hit: no harm
        cmpq    r0, 0
        bne     rh_out
        lda     r0, [shields]
        dec     r0
        sta     r0, [shields]
        movi8   r0, 60
        sta     r0, [blink]
        push    r4, r5
        movi8   r0, SFX_HIT
        movi8   r1, 1
        sys     SFX
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 0
        movi8   r3, 0
        movi    r4, 400
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        call    hud
rh_out: pop     r5, r7
        ret

; near: r0 = 1 if |r0 - r1| < r7 + r2.
near:   sub     r0, r1
        bpl     ne_abs
        neg     r0
ne_abs: add     r2, r7
        cmp     r0, r2
        movi8   r0, 0
        bcc     ne_out
        movi8   r0, 1
ne_out: ret

; explode: rock r4 (number r6) becomes an explosion for 12 frames.
explode:
        push    r4, r5
        movi8   r0, M_BOOM
        stb     r0, [r4+O_MESH]
        mov     r0, r6
        shlq    r0, 1
        addi    r0, boom_t
        movi8   r1, 12
        st      r1, [r0]
        movi8   r0, SFX_JUMP
        movi8   r1, 1
        sys     SFX
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 120
        movi8   r3, 0
        movi8   r4, 80
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        ret

; spawn: a new rock far ahead now and then; sooner and faster as the score grows.
spawn:  push    r4, r5, r6
        lda     r0, [next_rock]
        dec     r0
        sta     r0, [next_rock]
        beq     sp_go
        pop     r4, r5, r6
        ret
sp_go:  lda     r5, [score]     ; level = score / 100, up to 8
        movi8   r0, 100
        divu    r5, r0
        cmpq    r5, 7
        bls     sp_level
        movi8   r5, 8
sp_level:
        sys     RANDOM          ; the next one in 45 - 4 x level + 0..19 frames
        andi    r0, 15
        addi    r0, 45
        mov     r1, r5
        shlq    r1, 2
        sub     r0, r1
        sta     r0, [next_rock]
        movi8   r0, ROCK0       ; a free rock
        call    rec
        mov     r4, r0
        movi8   r6, 0
sp_find:
        ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     sp_found
        addi    r4, REC
        inc     r6
        cmpi8   r6, ROCKS
        bcs     sp_find
        pop     r4, r5, r6
        ret
sp_found:
        movi8   r0, M_ROCK
        stb     r0, [r4+O_MESH]
        sys     RANDOM          ; x -150..150, y -100..100, far away
        movi    r1, 301
        modu    r0, r1
        addi    r0, -150
        st      r0, [r4+O_X]
        sys     RANDOM
        movi8   r1, 201
        modu    r0, r1
        addi    r0, -100
        st      r0, [r4+O_Y]
        sys     RANDOM
        andi    r0, 255
        addi    r0, FAR - 200
        st      r0, [r4+O_Z]
        sys     RANDOM          ; size: scale 200..391
        andi    r0, 191
        addi    r0, 200
        st      r0, [r4+O_SCALE]
        sys     RANDOM          ; speed: 9 + 0..7 + level
        andi    r0, 7
        addi    r0, 9
        add     r0, r5
        mov     r1, r6
        shlq    r1, 1
        addi    r1, rock_v
        st      r0, [r1]
        movi8   r0, VISIBLE
        stb     r0, [r4+O_FLAGS]
        pop     r4, r5, r6
        ret

; autopilot: steer at the nearest rock ahead, and shoot when lined up.
autopilot:
        push    r4, r5, r6
        movi8   r0, ROCK0
        call    rec
        mov     r4, r0
        movi8   r5, ROCKS
        movi    r6, 0           ; the chosen rock's record
        movi    r3, 32767       ; its z
ap_next:
        ldb     r0, [r4+O_FLAGS]
        cmpq    r0, 0
        beq     ap_skip
        ldb     r0, [r4+O_MESH]
        cmpq    r0, M_ROCK
        bne     ap_skip
        ld      r0, [r4+O_Z]
        cmpi    r0, 150
        blt     ap_skip
        cmp     r0, r3
        bge     ap_skip
        mov     r3, r0
        mov     r6, r4
ap_skip:
        addi    r4, REC
        dbnz    r5, ap_next
        cmpq    r6, 0
        beq     ap_out
        ld      r0, [r6+O_X]    ; push towards it
        lda     r1, [ship_x]
        sub     r0, r1
        call    sign8
        sta     r0, [move_x]
        mov     r4, r1          ; r4 = |dx| < 10?
        ld      r0, [r6+O_Y]
        lda     r1, [ship_y]
        sub     r0, r1
        call    sign8
        sta     r0, [move_y]
        or      r4, r1
        bne     ap_out
        movi8   r0, 1
        sta     r0, [fire]
ap_out: pop     r4, r5, r6
        ret

; sign8: r0 = -1, 0 or 1 (0 within 8); r1 = 0 if within 8 (lined up), else 1.
sign8:  movi8   r1, 1
        cmpi    r0, 8
        bgt     sg_pos
        cmpi    r0, -8
        blt     sg_neg
        movi8   r0, 0
        movi8   r1, 0
        ret
sg_pos: movi8   r0, 1
        ret
sg_neg: movi    r0, -1
        ret

; show: the objects to the GPU.
show:   push    r4, r5
        movi    r4, objs
        movi8   r5, NOBJ
s_obj:  mov     r0, r4
        sys     G3D_OBJECT
        addi    r4, REC
        dbnz    r5, s_obj
        pop     r4, r5
        ret

; ship_lost: the ship explodes.
ship_lost:
        push    r4, r5
        movi8   r0, SFX_HIT
        movi8   r1, 0
        sys     SFX
        movi8   r0, M_BOOM
        stba    r0, [objs+O_MESH]
        movi8   r0, VISIBLE
        stba    r0, [objs+O_FLAGS]
        movi8   r5, 30
sl_loop:
        lda     r0, [objs+O_SCALE]
        addi    r0, 40
        sta     r0, [objs+O_SCALE]
        lda     r0, [objs+O_YAW]
        addi    r0, 2000
        sta     r0, [objs+O_YAW]
        call    lasers
        call    show
        sys     FRAME
        dbnz    r5, sl_loop
        movi8   r0, 0
        stba    r0, [objs+O_FLAGS]
        call    show
        pop     r4, r5
        ret

; game_over: the best score saved if beaten (not in the demo); a pause; a key after the
; first second makes the next game the player's.
game_over:
        push    r4, r5
        movi8   r0, 15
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

; hud: score, best and shields on row 0; the help (or DEMO) on row 1.
hud:    push    r4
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
        movi8   r0, 30
        movi8   r1, 0
        sys     LOCATE
        movi    r0, 0x000D
        sys     COLOR
        lda     r4, [shields]
hud_sh: cmpq    r4, 0
        beq     hud_row1
        movi    r0, 0x8B        ; a block per shield
        sys     PUTC
        movi8   r0, ' '
        sys     PUTC
        dec     r4
        bra     hud_sh
hud_row1:
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, 0x000E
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
        pop     r4
        ret

; stars: 120 dots on the bitmap, grey to white.
stars:  push    r4, r5
        movi8   r5, 120
st_dot: sys     RANDOM
        movi    r1, 320
        modu    r0, r1
        push    r0
        sys     RANDOM
        movi8   r1, 224
        modu    r0, r1
        addi    r0, 16
        mov     r1, r0
        sys     RANDOM
        andi    r0, 15
        addi    r0, 240
        mov     r4, r0          ; grey 240..255
        pop     r0
        movi8   r2, 1
        movi8   r3, 1
        sys     BMP_FILL
        dbnz    r5, st_dot
        pop     r4, r5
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
shields:    .word 0
demo:       .word 0
ship_x:     .word 0
ship_y:     .word 0
roll:       .word 0
move_x:     .word 0
move_y:     .word 0
fire:       .word 0
cool:       .word 0
blink:      .word 0
next_rock:  .word 0
t_left:     .word 0
t_right:    .word 0
t_up:       .word 0
t_down:     .word 0
t_fire:     .word 0
rock_v:     .zero ROCKS * 2
boom_t:     .zero ROCKS * 2
title_text: .asciz " METEOR   score "
best_label: .asciz "   best "
help_text:  .asciz "arrows: fly   Space: fire   Esc: quit"
demo_text:  .asciz "DEMO - an arrow key or the stick: play"
over_text:  .asciz " GAME OVER "
best_text:  .asciz " NEW BEST! "
failed:     .asciz "mesh refused, error "

camera:     .word   0, 30, -260         ; x, y, z
            .word   0, -600, 0          ; yaw, pitch, roll
            .byte   70                  ; fov
            .word   16, 2200            ; near, far

; id, kind_flags, colour, shades, pattern, tex_size
materials:  .byte   0, FLAT, 64, 16, 0, 0           ; hull: grey
            .byte   1, FLAT, 112, 16, 0, 0          ; cockpit: cyan
            .byte   2, FLAT, 64, 12, 0, 0           ; wings: darker grey
            .byte   3, FLAT, 96, 16, 0, 0           ; wing tips: red
            .byte   4, FLAT | UNLIT, 10, 1, 0, 0    ; engine: orange, always bright
            .byte   5, FLAT, 80, 16, 0, 0           ; rocks: brown-grey
            .byte   6, FLAT | UNLIT, 13, 1, 0, 0    ; lasers: light green
            .byte   7, FLAT, 128, 16, 0, 0          ; explosions: orange

meshes:     .word   M_SHIP, ship_nv, ship_nt, ship_verts, ship_tris
            .word   M_ROCK, rock_nv, rock_nt, rock_verts, rock_tris
            .word   M_LASER, laser_nv, laser_nt, laser_verts, laser_tris
            .word   M_BOOM, boom_nv, boom_nt, boom_verts, boom_tris

; 64 ship grey, 80 rock, 96 red, 112 cyan, 128 orange (dark to bright)
ramps:
        .word   0x1904, 0x2946, 0x31A7, 0x3A09, 0x4A6B, 0x52CC, 0x5B2E, 0x6B8F
        .word   0x73D1, 0x7C32, 0x8C94, 0x94F6, 0x9D57, 0xADB9, 0xB61A, 0xBE5C
        .word   0x18A2, 0x20E3, 0x2903, 0x3144, 0x3985, 0x41C6, 0x49E6, 0x5227
        .word   0x5A68, 0x62A9, 0x6AE9, 0x730A, 0x7B4B, 0x838C, 0x93CC, 0x9C0D
        .word   0x2841, 0x3061, 0x4061, 0x5081, 0x60A2, 0x68A2, 0x78C2, 0x88E3
        .word   0x9903, 0xA103, 0xB123, 0xC144, 0xD144, 0xD964, 0xE984, 0xF9A5
        .word   0x0925, 0x1186, 0x11E8, 0x1A4A, 0x22AC, 0x232D, 0x2B8F, 0x2BF1
        .word   0x3453, 0x34B4, 0x3D36, 0x3D98, 0x45FA, 0x465B, 0x4EBD, 0x4F3F
        .word   0x28C0, 0x3101, 0x4141, 0x5181, 0x61C1, 0x6A01, 0x7A62, 0x8AA2
        .word   0x9AE2, 0xA322, 0xB362, 0xC3A2, 0xD3E3, 0xDC43, 0xEC83, 0xFCC3

objs:       .zero   NOBJ * REC

; the models: python3 tools/gen_models.py ship rock laser boom
; ship: generated by tools/gen_mesh.py from tools/gen_models.py ship
; 180 vertices (x, y, z, nx, ny, nz), 88 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
ship_nv = 180
ship_nt = 88
ship_verts:
        .word   -7, -5, -26
        .byte   -127, 0, 0
        .word   -7, 5, 22
        .byte   -127, 0, 0
        .word   -7, 5, -26
        .byte   -127, 0, 0
        .word   -7, -5, 22
        .byte   -127, 0, 0
        .word   7, -5, 22
        .byte   127, 0, 0
        .word   7, 5, -26
        .byte   127, 0, 0
        .word   7, 5, 22
        .byte   127, 0, 0
        .word   7, -5, -26
        .byte   127, 0, 0
        .word   -7, -5, 22
        .byte   0, -127, 0
        .word   7, -5, -26
        .byte   0, -127, 0
        .word   7, -5, 22
        .byte   0, -127, 0
        .word   -7, -5, -26
        .byte   0, -127, 0
        .word   -7, 5, -26
        .byte   0, 127, 0
        .word   7, 5, 22
        .byte   0, 127, 0
        .word   7, 5, -26
        .byte   0, 127, 0
        .word   -7, 5, 22
        .byte   0, 127, 0
        .word   -7, -5, -26
        .byte   0, 0, -127
        .word   7, 5, -26
        .byte   0, 0, -127
        .word   7, -5, -26
        .byte   0, 0, -127
        .word   -7, 5, -26
        .byte   0, 0, -127
        .word   -7, 5, 22
        .byte   0, 0, 127
        .word   7, -5, 22
        .byte   0, 0, 127
        .word   7, 5, 22
        .byte   0, 0, 127
        .word   -7, -5, 22
        .byte   0, 0, 127
        .word   0, 0, 40
        .byte   0, -122, 34
        .word   -7, -5, 22
        .byte   0, -122, 34
        .word   7, -5, 22
        .byte   0, -122, 34
        .word   0, 0, 40
        .byte   118, 0, 46
        .word   7, -5, 22
        .byte   118, 0, 46
        .word   7, 5, 22
        .byte   118, 0, 46
        .word   0, 0, 40
        .byte   0, 122, 34
        .word   7, 5, 22
        .byte   0, 122, 34
        .word   -7, 5, 22
        .byte   0, 122, 34
        .word   0, 0, 40
        .byte   -118, 0, 46
        .word   -7, 5, 22
        .byte   -118, 0, 46
        .word   -7, -5, 22
        .byte   -118, 0, 46
        .word   -4, 5, -2
        .byte   -127, 0, 0
        .word   -4, 10, 16
        .byte   -127, 0, 0
        .word   -4, 10, -2
        .byte   -127, 0, 0
        .word   -4, 5, 16
        .byte   -127, 0, 0
        .word   4, 5, 16
        .byte   127, 0, 0
        .word   4, 10, -2
        .byte   127, 0, 0
        .word   4, 10, 16
        .byte   127, 0, 0
        .word   4, 5, -2
        .byte   127, 0, 0
        .word   -4, 5, 16
        .byte   0, -127, 0
        .word   4, 5, -2
        .byte   0, -127, 0
        .word   4, 5, 16
        .byte   0, -127, 0
        .word   -4, 5, -2
        .byte   0, -127, 0
        .word   -4, 10, -2
        .byte   0, 127, 0
        .word   4, 10, 16
        .byte   0, 127, 0
        .word   4, 10, -2
        .byte   0, 127, 0
        .word   -4, 10, 16
        .byte   0, 127, 0
        .word   -4, 5, -2
        .byte   0, 0, -127
        .word   4, 10, -2
        .byte   0, 0, -127
        .word   4, 5, -2
        .byte   0, 0, -127
        .word   -4, 10, -2
        .byte   0, 0, -127
        .word   -4, 10, 16
        .byte   0, 0, 127
        .word   4, 5, 16
        .byte   0, 0, 127
        .word   4, 10, 16
        .byte   0, 0, 127
        .word   -4, 5, 16
        .byte   0, 0, 127
        .word   -40, -2, -20
        .byte   -127, 0, 0
        .word   -40, 2, 4
        .byte   -127, 0, 0
        .word   -40, 2, -20
        .byte   -127, 0, 0
        .word   -40, -2, 4
        .byte   -127, 0, 0
        .word   -7, -2, 4
        .byte   127, 0, 0
        .word   -7, 2, -20
        .byte   127, 0, 0
        .word   -7, 2, 4
        .byte   127, 0, 0
        .word   -7, -2, -20
        .byte   127, 0, 0
        .word   -40, -2, 4
        .byte   0, -127, 0
        .word   -7, -2, -20
        .byte   0, -127, 0
        .word   -7, -2, 4
        .byte   0, -127, 0
        .word   -40, -2, -20
        .byte   0, -127, 0
        .word   -40, 2, -20
        .byte   0, 127, 0
        .word   -7, 2, 4
        .byte   0, 127, 0
        .word   -7, 2, -20
        .byte   0, 127, 0
        .word   -40, 2, 4
        .byte   0, 127, 0
        .word   -40, -2, -20
        .byte   0, 0, -127
        .word   -7, 2, -20
        .byte   0, 0, -127
        .word   -7, -2, -20
        .byte   0, 0, -127
        .word   -40, 2, -20
        .byte   0, 0, -127
        .word   -40, 2, 4
        .byte   0, 0, 127
        .word   -7, -2, 4
        .byte   0, 0, 127
        .word   -7, 2, 4
        .byte   0, 0, 127
        .word   -40, -2, 4
        .byte   0, 0, 127
        .word   7, -2, -20
        .byte   -127, 0, 0
        .word   7, 2, 4
        .byte   -127, 0, 0
        .word   7, 2, -20
        .byte   -127, 0, 0
        .word   7, -2, 4
        .byte   -127, 0, 0
        .word   40, -2, 4
        .byte   127, 0, 0
        .word   40, 2, -20
        .byte   127, 0, 0
        .word   40, 2, 4
        .byte   127, 0, 0
        .word   40, -2, -20
        .byte   127, 0, 0
        .word   7, -2, 4
        .byte   0, -127, 0
        .word   40, -2, -20
        .byte   0, -127, 0
        .word   40, -2, 4
        .byte   0, -127, 0
        .word   7, -2, -20
        .byte   0, -127, 0
        .word   7, 2, -20
        .byte   0, 127, 0
        .word   40, 2, 4
        .byte   0, 127, 0
        .word   40, 2, -20
        .byte   0, 127, 0
        .word   7, 2, 4
        .byte   0, 127, 0
        .word   7, -2, -20
        .byte   0, 0, -127
        .word   40, 2, -20
        .byte   0, 0, -127
        .word   40, -2, -20
        .byte   0, 0, -127
        .word   7, 2, -20
        .byte   0, 0, -127
        .word   7, 2, 4
        .byte   0, 0, 127
        .word   40, -2, 4
        .byte   0, 0, 127
        .word   40, 2, 4
        .byte   0, 0, 127
        .word   7, -2, 4
        .byte   0, 0, 127
        .word   -42, -3, -22
        .byte   -127, 0, 0
        .word   -42, 8, 0
        .byte   -127, 0, 0
        .word   -42, 8, -22
        .byte   -127, 0, 0
        .word   -42, -3, 0
        .byte   -127, 0, 0
        .word   -36, -3, 0
        .byte   127, 0, 0
        .word   -36, 8, -22
        .byte   127, 0, 0
        .word   -36, 8, 0
        .byte   127, 0, 0
        .word   -36, -3, -22
        .byte   127, 0, 0
        .word   -42, -3, 0
        .byte   0, -127, 0
        .word   -36, -3, -22
        .byte   0, -127, 0
        .word   -36, -3, 0
        .byte   0, -127, 0
        .word   -42, -3, -22
        .byte   0, -127, 0
        .word   -42, 8, -22
        .byte   0, 127, 0
        .word   -36, 8, 0
        .byte   0, 127, 0
        .word   -36, 8, -22
        .byte   0, 127, 0
        .word   -42, 8, 0
        .byte   0, 127, 0
        .word   -42, -3, -22
        .byte   0, 0, -127
        .word   -36, 8, -22
        .byte   0, 0, -127
        .word   -36, -3, -22
        .byte   0, 0, -127
        .word   -42, 8, -22
        .byte   0, 0, -127
        .word   -42, 8, 0
        .byte   0, 0, 127
        .word   -36, -3, 0
        .byte   0, 0, 127
        .word   -36, 8, 0
        .byte   0, 0, 127
        .word   -42, -3, 0
        .byte   0, 0, 127
        .word   36, -3, -22
        .byte   -127, 0, 0
        .word   36, 8, 0
        .byte   -127, 0, 0
        .word   36, 8, -22
        .byte   -127, 0, 0
        .word   36, -3, 0
        .byte   -127, 0, 0
        .word   42, -3, 0
        .byte   127, 0, 0
        .word   42, 8, -22
        .byte   127, 0, 0
        .word   42, 8, 0
        .byte   127, 0, 0
        .word   42, -3, -22
        .byte   127, 0, 0
        .word   36, -3, 0
        .byte   0, -127, 0
        .word   42, -3, -22
        .byte   0, -127, 0
        .word   42, -3, 0
        .byte   0, -127, 0
        .word   36, -3, -22
        .byte   0, -127, 0
        .word   36, 8, -22
        .byte   0, 127, 0
        .word   42, 8, 0
        .byte   0, 127, 0
        .word   42, 8, -22
        .byte   0, 127, 0
        .word   36, 8, 0
        .byte   0, 127, 0
        .word   36, -3, -22
        .byte   0, 0, -127
        .word   42, 8, -22
        .byte   0, 0, -127
        .word   42, -3, -22
        .byte   0, 0, -127
        .word   36, 8, -22
        .byte   0, 0, -127
        .word   36, 8, 0
        .byte   0, 0, 127
        .word   42, -3, 0
        .byte   0, 0, 127
        .word   42, 8, 0
        .byte   0, 0, 127
        .word   36, -3, 0
        .byte   0, 0, 127
        .word   -5, -3, -30
        .byte   -127, 0, 0
        .word   -5, 3, -26
        .byte   -127, 0, 0
        .word   -5, 3, -30
        .byte   -127, 0, 0
        .word   -5, -3, -26
        .byte   -127, 0, 0
        .word   5, -3, -26
        .byte   127, 0, 0
        .word   5, 3, -30
        .byte   127, 0, 0
        .word   5, 3, -26
        .byte   127, 0, 0
        .word   5, -3, -30
        .byte   127, 0, 0
        .word   -5, -3, -26
        .byte   0, -127, 0
        .word   5, -3, -30
        .byte   0, -127, 0
        .word   5, -3, -26
        .byte   0, -127, 0
        .word   -5, -3, -30
        .byte   0, -127, 0
        .word   -5, 3, -30
        .byte   0, 127, 0
        .word   5, 3, -26
        .byte   0, 127, 0
        .word   5, 3, -30
        .byte   0, 127, 0
        .word   -5, 3, -26
        .byte   0, 127, 0
        .word   -5, -3, -30
        .byte   0, 0, -127
        .word   5, 3, -30
        .byte   0, 0, -127
        .word   5, -3, -30
        .byte   0, 0, -127
        .word   -5, 3, -30
        .byte   0, 0, -127
        .word   -5, 3, -26
        .byte   0, 0, 127
        .word   5, -3, -26
        .byte   0, 0, 127
        .word   5, 3, -26
        .byte   0, 0, 127
        .word   -5, -3, -26
        .byte   0, 0, 127
ship_tris:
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
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   0, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   0, 0, 0, 0, 0, 0, 0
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
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   48, 51, 49
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   52, 53, 54
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   52, 55, 53
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   56, 57, 58
        .byte   1, 0, 0, 0, 0, 0, 0
        .word   56, 59, 57
        .byte   1, 0, 0, 0, 0, 0, 0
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
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   96, 99, 97
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   100, 101, 102
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   100, 103, 101
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   104, 105, 106
        .byte   2, 0, 0, 0, 0, 0, 0
        .word   104, 107, 105
        .byte   2, 0, 0, 0, 0, 0, 0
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
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   120, 123, 121
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   124, 125, 126
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   124, 127, 125
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   128, 129, 130
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   128, 131, 129
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   132, 133, 134
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   132, 135, 133
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   136, 137, 138
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   136, 139, 137
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   140, 141, 142
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   140, 143, 141
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   144, 145, 146
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   144, 147, 145
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   148, 149, 150
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   148, 151, 149
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   152, 153, 154
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   152, 155, 153
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   156, 157, 158
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   156, 159, 157
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   160, 161, 162
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   160, 163, 161
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   164, 165, 166
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   164, 167, 165
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   168, 169, 170
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   168, 171, 169
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   172, 173, 174
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   172, 175, 173
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   176, 177, 178
        .byte   4, 0, 0, 0, 0, 0, 0
        .word   176, 179, 177
        .byte   4, 0, 0, 0, 0, 0, 0
; rock: generated by tools/gen_mesh.py from tools/gen_models.py rock
; 192 vertices (x, y, z, nx, ny, nz), 64 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
rock_nv = 192
rock_nt = 64
rock_verts:
        .word   0, 27, 0
        .byte   54, 107, -44
        .word   13, 26, 13
        .byte   54, 107, -44
        .word   15, 20, 0
        .byte   54, 107, -44
        .word   0, -23, 0
        .byte   32, -122, -16
        .word   14, -20, 0
        .byte   32, -122, -16
        .word   11, -22, 11
        .byte   32, -122, -16
        .word   16, 7, 16
        .byte   126, 17, 3
        .word   15, 20, 0
        .byte   126, 17, 3
        .word   13, 26, 13
        .byte   126, 17, 3
        .word   28, 9, 0
        .byte   72, 84, 62
        .word   15, 20, 0
        .byte   72, 84, 62
        .word   16, 7, 16
        .byte   72, 84, 62
        .word   21, -10, 21
        .byte   91, 50, 73
        .word   28, 9, 0
        .byte   91, 50, 73
        .word   16, 7, 16
        .byte   91, 50, 73
        .word   35, -11, 0
        .byte   102, 37, 65
        .word   28, 9, 0
        .byte   102, 37, 65
        .word   21, -10, 21
        .byte   102, 37, 65
        .word   11, -22, 11
        .byte   67, -94, 53
        .word   35, -11, 0
        .byte   67, -94, 53
        .word   21, -10, 21
        .byte   67, -94, 53
        .word   14, -20, 0
        .byte   47, -117, -12
        .word   35, -11, 0
        .byte   47, -117, -12
        .word   11, -22, 11
        .byte   47, -117, -12
        .word   0, 27, 0
        .byte   -50, 100, 60
        .word   0, 19, 14
        .byte   -50, 100, 60
        .word   13, 26, 13
        .byte   -50, 100, 60
        .word   0, -23, 0
        .byte   42, -117, -27
        .word   11, -22, 11
        .byte   42, -117, -27
        .word   0, -28, 20
        .byte   42, -117, -27
        .word   0, 7, 23
        .byte   -35, 73, 97
        .word   13, 26, 13
        .byte   -35, 73, 97
        .word   0, 19, 14
        .byte   -35, 73, 97
        .word   16, 7, 16
        .byte   50, 21, 115
        .word   13, 26, 13
        .byte   50, 21, 115
        .word   0, 7, 23
        .byte   50, 21, 115
        .word   0, -9, 27
        .byte   49, 31, 113
        .word   16, 7, 16
        .byte   49, 31, 113
        .word   0, 7, 23
        .byte   49, 31, 113
        .word   21, -10, 21
        .byte   35, 45, 114
        .word   16, 7, 16
        .byte   35, 45, 114
        .word   0, -9, 27
        .byte   35, 45, 114
        .word   0, -28, 20
        .byte   32, -40, 116
        .word   21, -10, 21
        .byte   32, -40, 116
        .word   0, -9, 27
        .byte   32, -40, 116
        .word   11, -22, 11
        .byte   80, -92, 37
        .word   21, -10, 21
        .byte   80, -92, 37
        .word   0, -28, 20
        .byte   80, -92, 37
        .word   0, 27, 0
        .byte   40, 103, 62
        .word   -13, 25, 13
        .byte   40, 103, 62
        .word   0, 19, 14
        .byte   40, 103, 62
        .word   0, -23, 0
        .byte   -57, -110, -25
        .word   0, -28, 20
        .byte   -57, -110, -25
        .word   -10, -20, 10
        .byte   -57, -110, -25
        .word   -19, 9, 19
        .byte   10, 46, 118
        .word   0, 19, 14
        .byte   10, 46, 118
        .word   -13, 25, 13
        .byte   10, 46, 118
        .word   0, 7, 23
        .byte   -11, 76, 101
        .word   0, 19, 14
        .byte   -11, 76, 101
        .word   -19, 9, 19
        .byte   -11, 76, 101
        .word   -25, -11, 25
        .byte   -17, 37, 120
        .word   0, 7, 23
        .byte   -17, 37, 120
        .word   -19, 9, 19
        .byte   -17, 37, 120
        .word   0, -9, 27
        .byte   -14, 33, 122
        .word   0, 7, 23
        .byte   -14, 33, 122
        .word   -25, -11, 25
        .byte   -14, 33, 122
        .word   -10, -20, 10
        .byte   5, -106, 70
        .word   0, -9, 27
        .byte   5, -106, 70
        .word   -25, -11, 25
        .byte   5, -106, 70
        .word   0, -28, 20
        .byte   -95, -27, 79
        .word   0, -9, 27
        .byte   -95, -27, 79
        .word   -10, -20, 10
        .byte   -95, -27, 79
        .word   0, 27, 0
        .byte   -35, 122, -9
        .word   -16, 23, 0
        .byte   -35, 122, -9
        .word   -13, 25, 13
        .byte   -35, 122, -9
        .word   0, -23, 0
        .byte   12, -118, 46
        .word   -10, -20, 10
        .byte   12, -118, 46
        .word   -18, -25, 0
        .byte   12, -118, 46
        .word   -33, 11, 0
        .byte   -73, 104, 5
        .word   -13, 25, 13
        .byte   -73, 104, 5
        .word   -16, 23, 0
        .byte   -73, 104, 5
        .word   -19, 9, 19
        .byte   -86, 65, 67
        .word   -13, 25, 13
        .byte   -86, 65, 67
        .word   -33, 11, 0
        .byte   -86, 65, 67
        .word   -22, -7, 0
        .byte   -94, -59, 61
        .word   -19, 9, 19
        .byte   -94, -59, 61
        .word   -33, 11, 0
        .byte   -94, -59, 61
        .word   -25, -11, 25
        .byte   -123, 31, -9
        .word   -19, 9, 19
        .byte   -123, 31, -9
        .word   -22, -7, 0
        .byte   -123, 31, -9
        .word   -18, -25, 0
        .byte   -123, -25, -19
        .word   -25, -11, 25
        .byte   -123, -25, -19
        .word   -22, -7, 0
        .byte   -123, -25, -19
        .word   -10, -20, 10
        .byte   -10, -112, 59
        .word   -25, -11, 25
        .byte   -10, -112, 59
        .word   -18, -25, 0
        .byte   -10, -112, 59
        .word   0, 27, 0
        .byte   -31, 106, -62
        .word   -10, 19, -10
        .byte   -31, 106, -62
        .word   -16, 23, 0
        .byte   -31, 106, -62
        .word   0, -23, 0
        .byte   12, -126, 11
        .word   -18, -25, 0
        .byte   12, -126, 11
        .word   -13, -26, -13
        .byte   12, -126, 11
        .word   -16, 8, -16
        .byte   -63, 81, -75
        .word   -16, 23, 0
        .byte   -63, 81, -75
        .word   -10, 19, -10
        .byte   -63, 81, -75
        .word   -33, 11, 0
        .byte   -59, 83, -77
        .word   -16, 23, 0
        .byte   -59, 83, -77
        .word   -16, 8, -16
        .byte   -59, 83, -77
        .word   -24, -11, -24
        .byte   -71, 63, -85
        .word   -33, 11, 0
        .byte   -71, 63, -85
        .word   -16, 8, -16
        .byte   -71, 63, -85
        .word   -22, -7, 0
        .byte   -107, -66, 18
        .word   -33, 11, 0
        .byte   -107, -66, 18
        .word   -24, -11, -24
        .byte   -107, -66, 18
        .word   -13, -26, -13
        .byte   -109, -63, 18
        .word   -22, -7, 0
        .byte   -109, -63, 18
        .word   -24, -11, -24
        .byte   -109, -63, 18
        .word   -18, -25, 0
        .byte   -117, -24, -43
        .word   -22, -7, 0
        .byte   -117, -24, -43
        .word   -13, -26, -13
        .byte   -117, -24, -43
        .word   0, 27, 0
        .byte   -72, 103, -17
        .word   0, 24, -18
        .byte   -72, 103, -17
        .word   -10, 19, -10
        .byte   -72, 103, -17
        .word   0, -23, 0
        .byte   29, -124, -5
        .word   -13, -26, -13
        .byte   29, -124, -5
        .word   0, -23, -17
        .byte   29, -124, -5
        .word   0, 8, -25
        .byte   -89, 35, -84
        .word   -10, 19, -10
        .byte   -89, 35, -84
        .word   0, 24, -18
        .byte   -89, 35, -84
        .word   -16, 8, -16
        .byte   -46, 79, -88
        .word   -10, 19, -10
        .byte   -46, 79, -88
        .word   0, 8, -25
        .byte   -46, 79, -88
        .word   0, -8, -26
        .byte   -57, 7, -113
        .word   -16, 8, -16
        .byte   -57, 7, -113
        .word   0, 8, -25
        .byte   -57, 7, -113
        .word   -24, -11, -24
        .byte   -14, 52, -115
        .word   -16, 8, -16
        .byte   -14, 52, -115
        .word   0, -8, -26
        .byte   -14, 52, -115
        .word   0, -23, -17
        .byte   0, -67, -108
        .word   -24, -11, -24
        .byte   0, -67, -108
        .word   0, -8, -26
        .byte   0, -67, -108
        .word   -13, -26, -13
        .byte   -6, -75, -102
        .word   -24, -11, -24
        .byte   -6, -75, -102
        .word   0, -23, -17
        .byte   -6, -75, -102
        .word   0, 27, 0
        .byte   75, 101, -17
        .word   10, 19, -10
        .byte   75, 101, -17
        .word   0, 24, -18
        .byte   75, 101, -17
        .word   0, -23, 0
        .byte   -19, -125, -5
        .word   0, -23, -17
        .byte   -19, -125, -5
        .word   13, -25, -13
        .byte   -19, -125, -5
        .word   21, 10, -21
        .byte   70, 106, -8
        .word   0, 24, -18
        .byte   70, 106, -8
        .word   10, 19, -10
        .byte   70, 106, -8
        .word   0, 8, -25
        .byte   13, 49, -116
        .word   0, 24, -18
        .byte   13, 49, -116
        .word   21, 10, -21
        .byte   13, 49, -116
        .word   17, -8, -17
        .byte   21, -39, -119
        .word   0, 8, -25
        .byte   21, -39, -119
        .word   21, 10, -21
        .byte   21, -39, -119
        .word   0, -8, -26
        .byte   60, 6, -112
        .word   0, 8, -25
        .byte   60, 6, -112
        .word   17, -8, -17
        .byte   60, 6, -112
        .word   13, -25, -13
        .byte   59, -37, -106
        .word   0, -8, -26
        .byte   59, -37, -106
        .word   17, -8, -17
        .byte   59, -37, -106
        .word   0, -23, -17
        .byte   20, -66, -106
        .word   0, -8, -26
        .byte   20, -66, -106
        .word   13, -25, -13
        .byte   20, -66, -106
        .word   0, 27, 0
        .byte   54, 107, -43
        .word   15, 20, 0
        .byte   54, 107, -43
        .word   10, 19, -10
        .byte   54, 107, -43
        .word   0, -23, 0
        .byte   31, -115, 44
        .word   13, -25, -13
        .byte   31, -115, 44
        .word   14, -20, 0
        .byte   31, -115, 44
        .word   28, 9, 0
        .byte   75, 88, -52
        .word   10, 19, -10
        .byte   75, 88, -52
        .word   15, 20, 0
        .byte   75, 88, -52
        .word   21, 10, -21
        .byte   66, 108, -14
        .word   10, 19, -10
        .byte   66, 108, -14
        .word   28, 9, 0
        .byte   66, 108, -14
        .word   35, -11, 0
        .byte   116, 42, -31
        .word   21, 10, -21
        .byte   116, 42, -31
        .word   28, 9, 0
        .byte   116, 42, -31
        .word   17, -8, -17
        .byte   74, -46, -92
        .word   21, 10, -21
        .byte   74, -46, -92
        .word   35, -11, 0
        .byte   74, -46, -92
        .word   14, -20, 0
        .byte   40, -100, -67
        .word   17, -8, -17
        .byte   40, -100, -67
        .word   35, -11, 0
        .byte   40, -100, -67
        .word   13, -25, -13
        .byte   124, -28, -3
        .word   17, -8, -17
        .byte   124, -28, -3
        .word   14, -20, 0
        .byte   124, -28, -3
rock_tris:
        .word   0, 1, 2
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   3, 4, 5
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   6, 7, 8
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   9, 10, 11
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   15, 16, 17
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   18, 19, 20
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   21, 22, 23
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   39, 40, 41
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   42, 43, 44
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   45, 46, 47
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   48, 49, 50
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   51, 52, 53
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   54, 55, 56
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   57, 58, 59
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   60, 61, 62
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   63, 64, 65
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   66, 67, 68
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   69, 70, 71
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   72, 73, 74
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   75, 76, 77
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   78, 79, 80
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   81, 82, 83
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   84, 85, 86
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   87, 88, 89
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   90, 91, 92
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   93, 94, 95
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   96, 97, 98
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   99, 100, 101
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   102, 103, 104
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   105, 106, 107
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   108, 109, 110
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   111, 112, 113
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   114, 115, 116
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   117, 118, 119
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   120, 121, 122
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   123, 124, 125
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   126, 127, 128
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   129, 130, 131
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   132, 133, 134
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   135, 136, 137
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   138, 139, 140
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   141, 142, 143
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   144, 145, 146
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   147, 148, 149
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   150, 151, 152
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   153, 154, 155
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   156, 157, 158
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   159, 160, 161
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   162, 163, 164
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   165, 166, 167
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   168, 169, 170
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   171, 172, 173
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   174, 175, 176
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   177, 178, 179
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   180, 181, 182
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   183, 184, 185
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   186, 187, 188
        .byte   5, 0, 0, 0, 0, 0, 0
        .word   189, 190, 191
        .byte   5, 0, 0, 0, 0, 0, 0
; laser: generated by tools/gen_mesh.py from tools/gen_models.py laser
; 24 vertices (x, y, z, nx, ny, nz), 12 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
laser_nv = 24
laser_nt = 12
laser_verts:
        .word   -2, -2, -14
        .byte   -127, 0, 0
        .word   -2, 2, 14
        .byte   -127, 0, 0
        .word   -2, 2, -14
        .byte   -127, 0, 0
        .word   -2, -2, 14
        .byte   -127, 0, 0
        .word   2, -2, 14
        .byte   127, 0, 0
        .word   2, 2, -14
        .byte   127, 0, 0
        .word   2, 2, 14
        .byte   127, 0, 0
        .word   2, -2, -14
        .byte   127, 0, 0
        .word   -2, -2, 14
        .byte   0, -127, 0
        .word   2, -2, -14
        .byte   0, -127, 0
        .word   2, -2, 14
        .byte   0, -127, 0
        .word   -2, -2, -14
        .byte   0, -127, 0
        .word   -2, 2, -14
        .byte   0, 127, 0
        .word   2, 2, 14
        .byte   0, 127, 0
        .word   2, 2, -14
        .byte   0, 127, 0
        .word   -2, 2, 14
        .byte   0, 127, 0
        .word   -2, -2, -14
        .byte   0, 0, -127
        .word   2, 2, -14
        .byte   0, 0, -127
        .word   2, -2, -14
        .byte   0, 0, -127
        .word   -2, 2, -14
        .byte   0, 0, -127
        .word   -2, 2, 14
        .byte   0, 0, 127
        .word   2, -2, 14
        .byte   0, 0, 127
        .word   2, 2, 14
        .byte   0, 0, 127
        .word   -2, -2, 14
        .byte   0, 0, 127
laser_tris:
        .word   0, 1, 2
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   0, 3, 1
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   4, 5, 6
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   4, 7, 5
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   8, 9, 10
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   8, 11, 9
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   12, 15, 13
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   16, 17, 18
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   16, 19, 17
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   20, 21, 22
        .byte   6, 0, 0, 0, 0, 0, 0
        .word   20, 23, 21
        .byte   6, 0, 0, 0, 0, 0, 0
; boom: generated by tools/gen_mesh.py from tools/gen_models.py boom
; 108 vertices (x, y, z, nx, ny, nz), 36 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
boom_nv = 108
boom_nt = 36
boom_verts:
        .word   0, 15, 0
        .byte   5, 124, 29
        .word   6, 12, 11
        .byte   5, 124, 29
        .word   15, 15, 0
        .byte   5, 124, 29
        .word   0, -24, 0
        .byte   76, -100, 17
        .word   14, -14, 0
        .byte   76, -100, 17
        .word   8, -16, 14
        .byte   76, -100, 17
        .word   8, 0, 14
        .byte   94, 30, 80
        .word   15, 15, 0
        .byte   94, 30, 80
        .word   6, 12, 11
        .byte   94, 30, 80
        .word   26, 0, 0
        .byte   69, 53, 93
        .word   15, 15, 0
        .byte   69, 53, 93
        .word   8, 0, 14
        .byte   69, 53, 93
        .word   8, -16, 14
        .byte   76, 2, 102
        .word   26, 0, 0
        .byte   76, 2, 102
        .word   8, 0, 14
        .byte   76, 2, 102
        .word   14, -14, 0
        .byte   93, -82, 27
        .word   26, 0, 0
        .byte   93, -82, 27
        .word   8, -16, 14
        .byte   93, -82, 27
        .word   0, 15, 0
        .byte   29, 123, 15
        .word   -8, 15, 13
        .byte   29, 123, 15
        .word   6, 12, 11
        .byte   29, 123, 15
        .word   0, -24, 0
        .byte   -68, -69, 82
        .word   8, -16, 14
        .byte   -68, -69, 82
        .word   -5, -10, 8
        .byte   -68, -69, 82
        .word   -8, 0, 13
        .byte   23, -2, 125
        .word   6, 12, 11
        .byte   23, -2, 125
        .word   -8, 15, 13
        .byte   23, -2, 125
        .word   8, 0, 14
        .byte   -3, 27, 124
        .word   6, 12, 11
        .byte   -3, 27, 124
        .word   -8, 0, 13
        .byte   -3, 27, 124
        .word   -5, -10, 8
        .byte   -3, -57, 114
        .word   8, 0, 14
        .byte   -3, -57, 114
        .word   -8, 0, 13
        .byte   -3, -57, 114
        .word   8, -16, 14
        .byte   -49, 1, 117
        .word   8, 0, 14
        .byte   -49, 1, 117
        .word   -5, -10, 8
        .byte   -49, 1, 117
        .word   0, 15, 0
        .byte   4, 127, 0
        .word   -16, 16, 0
        .byte   4, 127, 0
        .word   -8, 15, 13
        .byte   4, 127, 0
        .word   0, -24, 0
        .byte   -37, -69, 100
        .word   -5, -10, 8
        .byte   -37, -69, 100
        .word   -16, -16, 0
        .byte   -37, -69, 100
        .word   -29, 0, 0
        .byte   -88, 74, 54
        .word   -8, 15, 13
        .byte   -88, 74, 54
        .word   -16, 16, 0
        .byte   -88, 74, 54
        .word   -8, 0, 13
        .byte   -67, -2, 108
        .word   -8, 15, 13
        .byte   -67, -2, 108
        .word   -29, 0, 0
        .byte   -67, -2, 108
        .word   -16, -16, 0
        .byte   -61, -50, 99
        .word   -8, 0, 13
        .byte   -61, -50, 99
        .word   -29, 0, 0
        .byte   -61, -50, 99
        .word   -5, -10, 8
        .byte   -43, -62, 102
        .word   -8, 0, 13
        .byte   -43, -62, 102
        .word   -16, -16, 0
        .byte   -43, -62, 102
        .word   0, 15, 0
        .byte   3, 94, -86
        .word   -4, 9, -7
        .byte   3, 94, -86
        .word   -16, 16, 0
        .byte   3, 94, -86
        .word   0, -24, 0
        .byte   -60, -112, -3
        .word   -16, -16, 0
        .byte   -60, -112, -3
        .word   -9, -19, -16
        .byte   -60, -112, -3
        .word   -10, 0, -17
        .byte   2, 93, -86
        .word   -16, 16, 0
        .byte   2, 93, -86
        .word   -4, 9, -7
        .byte   2, 93, -86
        .word   -29, 0, 0
        .byte   -73, 61, -84
        .word   -16, 16, 0
        .byte   -73, 61, -84
        .word   -10, 0, -17
        .byte   -73, 61, -84
        .word   -9, -19, -16
        .byte   -84, -4, -95
        .word   -29, 0, 0
        .byte   -84, -4, -95
        .word   -10, 0, -17
        .byte   -84, -4, -95
        .word   -16, -16, 0
        .byte   -96, -79, -24
        .word   -29, 0, 0
        .byte   -96, -79, -24
        .word   -9, -19, -16
        .byte   -96, -79, -24
        .word   0, 15, 0
        .byte   13, 90, -88
        .word   4, 8, -7
        .byte   13, 90, -88
        .word   -4, 9, -7
        .byte   13, 90, -88
        .word   0, -24, 0
        .byte   41, -105, -59
        .word   -9, -19, -16
        .byte   41, -105, -59
        .word   7, -14, -13
        .byte   41, -105, -59
        .word   13, 0, -23
        .byte   13, 116, -51
        .word   -4, 9, -7
        .byte   13, 116, -51
        .word   4, 8, -7
        .byte   13, 116, -51
        .word   -10, 0, -17
        .byte   -20, 98, -78
        .word   -4, 9, -7
        .byte   -20, 98, -78
        .word   13, 0, -23
        .byte   -20, 98, -78
        .word   7, -14, -13
        .byte   -27, -64, -107
        .word   -10, 0, -17
        .byte   -27, -64, -107
        .word   13, 0, -23
        .byte   -27, -64, -107
        .word   -9, -19, -16
        .byte   29, -3, -124
        .word   -10, 0, -17
        .byte   29, -3, -124
        .word   7, -14, -13
        .byte   29, -3, -124
        .word   0, 15, 0
        .byte   3, 88, -92
        .word   15, 15, 0
        .byte   3, 88, -92
        .word   4, 8, -7
        .byte   3, 88, -92
        .word   0, -24, 0
        .byte   74, -97, -34
        .word   7, -14, -13
        .byte   74, -97, -34
        .word   14, -14, 0
        .byte   74, -97, -34
        .word   26, 0, 0
        .byte   48, 37, -112
        .word   4, 8, -7
        .byte   48, 37, -112
        .word   15, 15, 0
        .byte   48, 37, -112
        .word   13, 0, -23
        .byte   50, 113, -29
        .word   4, 8, -7
        .byte   50, 113, -29
        .word   26, 0, 0
        .byte   50, 113, -29
        .word   14, -14, 0
        .byte   87, -77, -50
        .word   13, 0, -23
        .byte   87, -77, -50
        .word   26, 0, 0
        .byte   87, -77, -50
        .word   7, -14, -13
        .byte   95, -71, -47
        .word   13, 0, -23
        .byte   95, -71, -47
        .word   14, -14, 0
        .byte   95, -71, -47
boom_tris:
        .word   0, 1, 2
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   3, 4, 5
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   6, 7, 8
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   9, 10, 11
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   12, 13, 14
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   15, 16, 17
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   18, 19, 20
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   21, 22, 23
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   24, 25, 26
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   27, 28, 29
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   30, 31, 32
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   33, 34, 35
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   36, 37, 38
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   39, 40, 41
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   42, 43, 44
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   45, 46, 47
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   48, 49, 50
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   51, 52, 53
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   54, 55, 56
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   57, 58, 59
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   60, 61, 62
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   63, 64, 65
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   66, 67, 68
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   69, 70, 71
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   72, 73, 74
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   75, 76, 77
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   78, 79, 80
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   81, 82, 83
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   84, 85, 86
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   87, 88, 89
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   90, 91, 92
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   93, 94, 95
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   96, 97, 98
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   99, 100, 101
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   102, 103, 104
        .byte   7, 0, 0, 0, 0, 0, 0
        .word   105, 106, 107
        .byte   7, 0, 0, 0, 0, 0, 0
