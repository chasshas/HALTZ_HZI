; BUNKER: a first-person shooter drawn by the CPU, ray by ray, like the 1990s classics. The view
; is 160 x 80 pixels, shown at 2 x 2 (320 x 160). For each of its 160 columns the program sends
; a ray through the map, cell boundary by cell boundary (DDA), until it meets a wall; the
; distance gives the wall's height, where the ray hit gives the column of the texture. Walls are
; darker on one side and far away (four shades: one OR per pixel). The drones are drawn after
; the walls, column by column, behind nearer walls (a depth per column). Then the 80 rows go
; to the GPU (BMP_PIXELS, and BMP_COPY doubles each row). About 140,000 instructions a frame.
; The gun is four sprites; the text layer is the panel at the bottom with a map.
; Keys: up / down (W S) walk, left / right turn, A D step aside, Space or Ctrl shoot, Esc quit.
; The stick walks and turns, its button shoots. Nobody playing: the demo walks a tour of the
; level and shoots what it meets (DEMO); a key starts a game. Clear all the drones for the
; next round (faster). The best number of drones is kept in the save area.
; The data (textures, drone, gun, tables, level) are made by tools/gen_bunker.py.
;   python3 tools/hzasm.py tools/vm-examples/bunker.s
;   build-sim/hzsim tools/vm-examples/bunker.hzp

        .title  "BUNKER"

FB         = 0x8000         ; the frame: 80 rows of 320 bytes (each pixel twice)
ZBUF       = 0xE400         ; the wall's distance in each of the 160 columns
VIEW_W     = 160
VIEW_H     = 80
MAP_W      = 32             ; the map: 32 x 24 cells, row stride 32
NMON_MAX   = 16
MREC       = 16             ; a drone: x, y, state, hp, timer, depth, screen x, flash
M_X        = 0
M_Y        = 2
M_STATE    = 4              ; 0 gone, 1 waiting, 2 hunting, 3 bursting
M_HP       = 6
M_T        = 8
M_DEPTH    = 10
M_SX       = 12
M_FLASH    = 14
RAD        = 64             ; the player's size: a quarter cell around the centre
NONE       = 0xFFFF
LAYERS_BMP_SPR_TEXT = 0x0D
SPR_GUN    = 0x81           ; visible, palette bank 1
HUD_BG     = 41 + 128       ; dark metal, half shade
KEY_ESCAPE = 0x29
SFX_KEY    = 2
SFX_OK     = 3
SFX_ERROR  = 4
SFX_COIN   = 5
SFX_POWER  = 7
SFX_DOWN   = 8
SFX_HIT    = 12
LED_FLASH  = 3
VOICE_B    = 1

start:  sys     GFX_INIT
        movi8   r0, 0
        movi    r1, pal
        movi    r2, 256
        sys     PALETTE
        movi8   r0, LAYERS_BMP_SPR_TEXT
        sys     LAYERS
        movi8   r0, 1           ; the gun's patterns: 1-4, the flash 5
        movi    r1, gun
        push    r4
        movi8   r4, 5
gl:     push    r0, r1
        sys     PATTERN_LOAD
        pop     r0, r1
        inc     r0
        addi    r1, 128
        dbnz    r4, gl
        pop     r4
        movi8   r0, 0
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
frame:  call    clock
        call    controls
        lda     r0, [restart]
        cmpq    r0, 0
        bne     new_game
        call    drones
        call    cast
        call    sprites
        call    show
        call    hud
        sys     FRAME
        call    count_fps
        lda     r0, [health]
        cmpq    r0, 0
        bgt     frame
        call    game_over
        bra     new_game

quit:   movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT

; ---- setting up ----

setup:  push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [restart]
        sta     r0, [kills]
        sta     r0, [fire_cd]
        sta     r0, [recoil]
        sta     r0, [flash]
        sta     r0, [hurt]
        sta     r0, [wp]
        sta     r0, [ang]
        sta     r0, [frames]
        movi8   r0, 100
        sta     r0, [health]
        movi8   r0, 1
        sta     r0, [round]
        movi8   r0, 120
        sta     r0, [message]
        lda     r0, [start_xy]
        sta     r0, [posx]
        lda     r0, [start_xy + 2]
        sta     r0, [posy]
        call    spawn_all
        movi    r0, 0x0001      ; the text layer: clear
        sys     COLOR
        sys     CLS
        movi8   r0, 0           ; the panel at the bottom
        movi8   r1, 160
        movi    r2, 320
        movi8   r3, 80
        movi8   r4, HUD_BG
        sys     BMP_FILL
        movi8   r0, 0
        movi8   r1, 160
        movi    r2, 320
        movi8   r3, 2
        movi8   r4, 45
        sys     BMP_FILL
        movi    r0, 246         ; the map's frame
        movi8   r1, 178
        movi8   r2, 72
        movi8   r3, 56
        movi8   r4, 40 + 192
        sys     BMP_FILL
        movi8   r7, 0           ; the map, cell by cell (2 x 2 pixels)
        movi    r6, map
ms_l:   ldb     r0, [r6]
        addi    r0, mapcol
        ldb     r4, [r0]
ms_c:   mov     r0, r7
        andi    r0, 31
        shlq    r0, 1
        addi    r0, 250
        mov     r1, r7
        shrq    r1, 5
        shlq    r1, 1
        addi    r1, 182
        movi8   r2, 2
        movi8   r3, 2
        sys     BMP_FILL
        inc     r6
        inc     r7
        cmpi    r7, 32 * 24
        bcs     ms_l
        movi    r0, NONE
        sta     r0, [dot_x]
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 21
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi    r0, t_labels
        movi8   r1, 1
        movi8   r2, 23
        call    lines_at
        movi    r0, 0x0009
        sys     COLOR
        movi    r0, t_help
        lda     r1, [demo]
        cmpq    r1, 0
        beq     su_help
        movi    r0, 0x0006
        sys     COLOR
        movi    r0, t_demo
su_help:
        movi8   r1, 14
        movi8   r2, 21
        call    lines_at
        movi    r0, 0x0001      ; the cross in the middle of the view
        sys     COLOR
        movi8   r0, 20
        movi8   r1, 10
        sys     LOCATE
        movi8   r0, '+'
        sys     PUTC
        movi    r0, 0xFFFF
        sta     r0, [shown_hp]
        sta     r0, [shown_k]
        call    hide
        sys     TIME_MS
        sta     r0, [last_ms]
        sta     r0, [second]
        call    music
        pop     r4, r5, r6, r7
        ret

; spawn_all: every drone back at its place, waiting; more life from round 3.
spawn_all:
        push    r4, r5
        ldba    r5, [monsters]
        sta     r5, [nmon]
        movi    r4, mons
        movi    r3, monsters + 1
sa_l:   ld      r0, [r3]
        st      r0, [r4+M_X]
        ld      r0, [r3+2]
        st      r0, [r4+M_Y]
        movi8   r0, 1
        st      r0, [r4+M_STATE]
        movi8   r0, 2
        lda     r1, [round]
        cmpq    r1, 3
        bcs     sa_hp
        movi8   r0, 3
sa_hp:  st      r0, [r4+M_HP]
        movi8   r0, 0
        st      r0, [r4+M_T]
        st      r0, [r4+M_FLASH]
        addq    r3, 4
        addi    r4, MREC
        dbnz    r5, sa_l
        pop     r4, r5
        ret

; music: a slow dark bass line on voice A, looping (an original tune).
music:  push    r4
        movi8   r0, 1
        movi8   r1, 120
        sys     VOLUME
        movi8   r0, 0
        movi8   r1, 3
        movi8   r2, 140
        movi    r3, tune
        movi8   r4, TUNE_N
        sys     NOTES
        pop     r4
        ret

; clock: dt = milliseconds since the last frame (1-60): moves are by time, not by frame.
clock:  sys     TIME_MS
        lda     r1, [last_ms]
        sta     r0, [last_ms]
        sub     r0, r1
        cmpq    r0, 1
        bcc     ck_lo
        movi8   r0, 1
ck_lo:  cmpi8   r0, 60
        bls     ck_hi
        movi8   r0, 60
ck_hi:  sta     r0, [dt]
        ret

; ---- 32-bit helpers (for the drones: a few calls a frame) ----

; umul: r1:r0 = r0 x r1, unsigned 32 bits.
umul:   push    r2, r3, r4, r5
        mov     r2, r0          ; a = r2 (ah:al), b = r3 (bh:bl)
        mov     r3, r1
        mov     r0, r2          ; p0 = al x bl
        zxb     r0
        mov     r1, r3
        zxb     r1
        mul     r0, r1
        mov     r4, r2          ; p1 = al x bh
        zxb     r4
        mov     r1, r3
        shrq    r1, 8
        mul     r4, r1
        mov     r5, r2          ; p2 = ah x bl
        shrq    r5, 8
        mov     r1, r3
        zxb     r1
        mul     r5, r1
        shrq    r2, 8           ; p3 = ah x bh
        shrq    r3, 8
        mul     r2, r3
        movi8   r3, 0           ; mid = p1 + p2 (17 bits: carry in r3)
        add     r4, r5
        bcc     um_m
        movi    r3, 0x0100
um_m:   mov     r1, r4          ; lo = p0 + mid << 8
        shlq    r1, 8
        add     r0, r1
        bcc     um_c
        inc     r2
um_c:   shrq    r4, 8           ; hi = p3 + mid >> 8 + carries
        add     r2, r4
        add     r2, r3
        mov     r1, r2
        pop     r2, r3, r4, r5
        ret

; smul: r1:r0 = r0 x r1, signed 32 bits.
smul:   push    r2
        mov     r2, r0
        xor     r2, r1
        cmpq    r0, 0
        bge     sm_a
        neg     r0
sm_a:   cmpq    r1, 0
        bge     sm_b
        neg     r1
sm_b:   call    umul
        cmpq    r2, 0
        bge     sm_out
        not     r0              ; negate r1:r0
        not     r1
        addq    r0, 1
        bcc     sm_out
        inc     r1
sm_out: pop     r2
        ret

; sdiv: r0 = (r1:r0) / r2, signed (r2 > 0), saturated to -32767..32767.
sdiv:   push    r3, r4, r5
        movi8   r5, 0           ; negative?
        cmpq    r1, 0
        bge     sd_pos
        movi8   r5, 1
        not     r0
        not     r1
        addq    r0, 1
        bcc     sd_pos
        inc     r1
sd_pos: cmp     r1, r2          ; too big for 16 bits
        bcs     sd_go
        movi    r0, 32767
        bra     sd_sign
sd_go:  movi8   r4, 16          ; shift and subtract
sd_bit: shlq    r0, 1
        mov     r3, r1
        adc     r1, r3          ; r1 = r1 * 2 + the bit out of r0; C = the bit out of r1
        bcs     sd_sub
        cmp     r1, r2
        bcs     sd_next
sd_sub: sub     r1, r2
        inc     r0
sd_next:
        dbnz    r4, sd_bit
        cmpi    r0, 32767
        bls     sd_sign
        movi    r0, 32767
sd_sign:
        cmpq    r5, 0
        beq     sd_out
        neg     r0
sd_out: pop     r3, r4, r5
        ret

; mul88: r0 = r0 x r1 >> 8, unsigned, r0 at most 256. Keeps r2-r7.
mul88:  push    r2
        mov     r2, r1
        shrq    r2, 8
        mul     r2, r0          ; a x bh
        zxb     r1
        mul     r1, r0          ; a x bl
        shrq    r1, 8
        mov     r0, r2
        add     r0, r1
        pop     r2
        ret

; ---- the map ----

; solid: r0 = the map cell at (x r0, y r1) (8.8), not 0 for a wall or outside. Keeps r1-r7.
solid:  push    r1
        shrq    r0, 8
        shrq    r1, 8
        cmpi8   r0, MAP_W
        bcc     so_out
        cmpi8   r1, 24
        bcc     so_out
        shlq    r1, 5
        add     r0, r1
        addi    r0, map
        ldb     r0, [r0]
        pop     r1
        ret
so_out: movi8   r0, 1
        pop     r1
        ret

; blocked: r0 = 0 if something of size RAD fits at (r0, r1). Keeps r2-r7.
blocked:
        push    r2, r3
        mov     r2, r0
        mov     r3, r1
        addi    r0, -RAD
        addi    r1, -RAD
        call    solid
        cmpq    r0, 0
        bne     bl_out
        mov     r0, r2
        addi    r0, RAD
        mov     r1, r3
        addi    r1, -RAD
        call    solid
        cmpq    r0, 0
        bne     bl_out
        mov     r0, r2
        addi    r0, -RAD
        mov     r1, r3
        addi    r1, RAD
        call    solid
        cmpq    r0, 0
        bne     bl_out
        mov     r0, r2
        addi    r0, RAD
        mov     r1, r3
        addi    r1, RAD
        call    solid
bl_out: pop     r2, r3
        ret

; walk: the player moves by (r0, r1) (8.8), x and y apart, so it slides along walls.
walk:   push    r4, r5
        mov     r4, r0
        mov     r5, r1
        lda     r0, [posx]
        add     r0, r4
        lda     r1, [posy]
        call    blocked
        cmpq    r0, 0
        bne     wk_y
        lda     r0, [posx]
        add     r0, r4
        sta     r0, [posx]
wk_y:   lda     r0, [posx]
        lda     r1, [posy]
        add     r1, r5
        call    blocked
        cmpq    r0, 0
        bne     wk_out
        lda     r0, [posy]
        add     r0, r5
        sta     r0, [posy]
wk_out: pop     r4, r5
        ret

; step: walks r0 (8.8, signed) along the angle r1.
step:   push    r4
        mov     r4, r0
        mov     r0, r1
        sys     SINCOS          ; r0 sin, r1 cos
        sarq    r0, 6
        sarq    r1, 6
        mul     r0, r4
        sarq    r0, 8
        mul     r1, r4
        sarq    r1, 8
        push    r0
        mov     r0, r1
        pop     r1
        call    walk
        pop     r4
        ret

; ---- input ----

; controls: keys, stick or the demo turn, walk and shoot.
controls:
        push    r4, r5, r6
        lda     r0, [fire_cd]
        cmpq    r0, 0
        beq     ct_keys
        dec     r0
        sta     r0, [fire_cd]
ct_keys:
        sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     ct_held
        cmpi8   r1, KEY_ESCAPE
        bne     ct_k
        jmp     quit
ct_k:   lda     r2, [demo]
        cmpq    r2, 0
        beq     ct_press
        call    take_over
        jmp     ct_out
ct_press:
        movi    r2, acts        ; a press keeps its action on for 8 frames (keyboards that
        movi8   r3, 0           ; only send presses)
ct_find:
        ldb     r4, [r2]
        cmp     r4, r1
        beq     ct_hit
        ldb     r4, [r2+1]
        cmp     r4, r1
        beq     ct_hit
        addq    r2, 2
        inc     r3
        cmpq    r3, 7
        bcs     ct_find
        bra     ct_keys
ct_hit: addi    r3, timers
        movi8   r0, 8
        stb     r0, [r3]
        bra     ct_keys
ct_held:
        lda     r0, [demo]
        cmpq    r0, 0
        beq     ct_play
        sys     STICK           ; the demo: a push of the stick takes over
        cmpi    r0, 700
        bgt     ct_take
        cmpi    r0, -700
        blt     ct_take
        cmpq    r2, 0
        bne     ct_take
        call    autopilot
        jmp     ct_out
ct_take:
        call    take_over
        jmp     ct_out
ct_play:
        movi8   r6, 0           ; r6: one bit per action on now
        movi8   r5, 0
        movi    r4, acts
ct_act: movi8   r0, 1           ; action r5 on? its timer, its two keys
        shl     r0, r5
        push    r0
        mov     r0, r5
        addi    r0, timers
        ldb     r1, [r0]
        cmpq    r1, 0
        beq     ct_hk
        dec     r1
        stb     r1, [r0]
        bra     ct_on
ct_hk:  ldb     r0, [r4]
        sys     KEY_HELD
        cmpq    r0, 0
        bne     ct_on
        ldb     r0, [r4+1]
        cmpq    r0, 0
        beq     ct_off
        sys     KEY_HELD
        cmpq    r0, 0
        beq     ct_off
ct_on:  pop     r0
        or      r6, r0
        bra     ct_nx
ct_off: pop     r0
ct_nx:  addq    r4, 2
        inc     r5
        cmpq    r5, 7
        bcs     ct_act
        lda     r5, [dt]        ; turn: 20 units a millisecond (about 110 degrees a second)
        movi8   r0, 20
        mul     r5, r0
        mov     r0, r6
        andi    r0, 1
        beq     ct_r
        lda     r0, [ang]
        sub     r0, r5
        sta     r0, [ang]
ct_r:   mov     r0, r6
        andi    r0, 2
        beq     ct_stk
        lda     r0, [ang]
        add     r0, r5
        sta     r0, [ang]
ct_stk: sys     STICK           ; r0 x, r1 y, r2 buttons
        push    r1
        cmpq    r2, 0
        beq     ct_sx
        ori     r6, 0x40
ct_sx:  movi8   r1, 10          ; turn: x / 50 a millisecond
        divs    r0, r1
        lda     r1, [dt]
        mul     r0, r1
        movi8   r1, 5
        divs    r0, r1
        lda     r1, [ang]
        add     r1, r0
        sta     r1, [ang]
        pop     r1              ; walk: forward speed from the keys and the stick
        movi8   r5, 0
        mov     r0, r6
        andi    r0, 4
        beq     ct_bk
        addi    r5, 100
ct_bk:  mov     r0, r6
        andi    r0, 8
        beq     ct_sy
        addi    r5, -100
ct_sy:  movi8   r0, 10
        divs    r1, r0
        add     r5, r1          ; -100..100
        cmpq    r5, 0
        beq     ct_side
        lda     r0, [dt]        ; 8.8 units: speed x dt x 3 / 400 (3 cells a second)
        mul     r0, r5
        movi    r1, 133
        divs    r0, r1
        lda     r1, [ang]
        call    step
ct_side:
        mov     r0, r6          ; step aside: at the angle -+ 90 degrees
        andi    r0, 0x30
        beq     ct_fire
        lda     r0, [dt]
        movi8   r1, 3
        mul     r0, r1
        shrq    r0, 2
        lda     r1, [ang]
        addi    r1, 16384
        mov     r2, r6
        andi    r2, 0x10
        beq     ct_sr
        addi    r1, -32768
ct_sr:  call    step
ct_fire:
        mov     r0, r6
        andi    r0, 0x40
        beq     ct_out
        call    fire
ct_out: pop     r4, r5, r6
        ret

; take_over: a key in the demo: a new game for the player.
take_over:
        movi8   r0, 0
        sta     r0, [demo]
        movi8   r0, 1
        sta     r0, [restart]
        movi8   r0, SFX_OK
        movi8   r1, VOICE_B
        sys     SFX
        ret

; fire: a shot, if the gun is ready. The drone in the middle of the view (aim) is hit.
fire:   lda     r0, [fire_cd]
        cmpq    r0, 0
        beq     fi_go
        ret
fi_go:  push    r4
        movi8   r0, 12
        sta     r0, [fire_cd]
        movi8   r0, 6
        sta     r0, [recoil]
        movi8   r0, 3
        sta     r0, [flash]
        lda     r4, [aim]
        cmpi    r4, NONE
        bne     fi_hit
        movi8   r0, SFX_KEY     ; a miss
        movi8   r1, VOICE_B
        sys     SFX
        pop     r4
        ret
fi_hit: movi8   r0, 8
        st      r0, [r4+M_FLASH]
        movi8   r0, 2           ; it hunts now
        st      r0, [r4+M_STATE]
        ld      r0, [r4+M_HP]
        dec     r0
        st      r0, [r4+M_HP]
        bne     fi_hurt
        movi8   r0, 3           ; it bursts
        st      r0, [r4+M_STATE]
        movi8   r0, 24
        st      r0, [r4+M_T]
        lda     r0, [kills]
        inc     r0
        sta     r0, [kills]
        movi8   r0, SFX_DOWN
        movi8   r1, VOICE_B
        sys     SFX
        pop     r4
        ret
fi_hurt:
        movi8   r0, SFX_HIT
        movi8   r1, VOICE_B
        sys     SFX
        pop     r4
        ret

; autopilot: the demo walks from point to point of its tour, and turns to a drone that is
; near and hunting, and shoots what is in the middle of the view.
autopilot:
        push    r4, r5, r6, r7
        lda     r0, [wp]        ; the next point of the tour
        shlq    r0, 2
        addi    r0, path + 1
        ld      r4, [r0]
        ld      r5, [r0+2]
        movi8   r7, 1           ; r7 = 1: walk
        call    threat          ; a drone close by? r0 = its record or NONE
        cmpi    r0, NONE
        beq     au_go
        ld      r4, [r0+M_X]
        ld      r5, [r0+M_Y]
        movi8   r7, 0
au_go:  lda     r0, [posx]      ; dx, dy to it
        sub     r4, r0
        lda     r0, [posy]
        sub     r5, r0
        cmpq    r7, 0
        beq     au_turn
        mov     r0, r4          ; there: the next point
        cmpi    r0, -96
        blt     au_turn
        cmpi    r0, 96
        bgt     au_turn
        mov     r0, r5
        cmpi    r0, -96
        blt     au_turn
        cmpi    r0, 96
        bgt     au_turn
        lda     r0, [wp]
        inc     r0
        ldba    r1, [path]
        cmp     r0, r1
        bcs     au_wp
        movi8   r0, 0
au_wp:  sta     r0, [wp]
        bra     au_fire
au_turn:
        lda     r0, [ang]       ; cross = c dy - s dx, dot = c dx + s dy (small scales)
        sys     SINCOS
        sarq    r0, 8           ; s, c: 64 = 1
        sarq    r1, 8
        sarq    r4, 5
        sarq    r5, 5
        mov     r2, r1
        mul     r2, r5
        mov     r3, r0
        mul     r3, r4
        sub     r2, r3          ; cross
        mul     r1, r4
        mul     r0, r5
        add     r0, r1          ; dot
        mov     r6, r0
        lda     r1, [dt]        ; turn towards it
        movi8   r0, 16
        mul     r1, r0
        lda     r0, [ang]
        cmpq    r2, 0
        bge     au_right
        sub     r0, r1
        bra     au_set
au_right:
        add     r0, r1
au_set: sta     r0, [ang]
        cmpq    r7, 0
        beq     au_fire
        cmpq    r6, 0           ; walk when it is ahead (|cross| < dot / 2)
        ble     au_fire
        mov     r0, r2
        cmpq    r0, 0
        bge     au_abs
        neg     r0
au_abs: shrq    r6, 1
        cmp     r0, r6
        bcc     au_fire
        lda     r0, [dt]
        movi8   r1, 3
        mul     r0, r1
        shrq    r0, 2
        lda     r1, [ang]
        call    step
au_fire:
        lda     r0, [aim]
        cmpi    r0, NONE
        beq     au_out
        ld      r1, [r0+M_DEPTH] ; near enough
        cmpi    r1, 6 * 256
        bcc     au_out
        call    fire
au_out: pop     r4, r5, r6, r7
        ret

; threat: r0 = the nearest hunting drone within 4 cells (|dx| + |dy|), or NONE.
threat: push    r4, r5, r6
        movi    r6, NONE
        movi    r5, 4 * 256     ; the nearest so far
        movi    r4, mons
        lda     r3, [nmon]
th_l:   ld      r0, [r4+M_STATE]
        cmpq    r0, 2
        bne     th_n
        ld      r0, [r4+M_X]
        lda     r1, [posx]
        sub     r0, r1
        bpl     th_x
        neg     r0
th_x:   ld      r1, [r4+M_Y]
        lda     r2, [posy]
        sub     r1, r2
        bpl     th_y
        neg     r1
th_y:   add     r0, r1
        cmp     r0, r5
        bcc     th_n
        mov     r5, r0
        mov     r6, r4
th_n:   addi    r4, MREC
        dbnz    r3, th_l
        mov     r0, r6
        pop     r4, r5, r6
        ret

; ---- the drones ----

; drones: they wait until they see the player (or it comes near), then fly at it and zap it
; when they are within a cell. Faster each round.
drones: push    r4, r5, r6, r7
        movi    r4, mons
        lda     r7, [nmon]
        movi8   r6, 0           ; still there
dr_l:   ld      r0, [r4+M_FLASH]
        cmpq    r0, 0
        beq     dr_st
        dec     r0
        st      r0, [r4+M_FLASH]
dr_st:  ld      r0, [r4+M_STATE]
        cmpq    r0, 0
        bne     dr_here
        jmp     dr_next
dr_here:
        inc     r6
        cmpq    r0, 3
        bne     dr_alive
        ld      r0, [r4+M_T]    ; bursting
        dec     r0
        st      r0, [r4+M_T]
        bne     dr_nx
        movi8   r0, 0
        st      r0, [r4+M_STATE]
dr_nx:  jmp     dr_next
dr_alive:
        ld      r1, [r4+M_X]    ; dx, dy to the player
        lda     r0, [posx]
        sub     r0, r1
        mov     r2, r0
        ld      r1, [r4+M_Y]
        lda     r0, [posy]
        sub     r0, r1
        mov     r3, r0
        ld      r0, [r4+M_STATE]
        cmpq    r0, 2
        beq     dr_hunt
        mov     r0, r2          ; waiting: wakes up within 2 cells
        bpl     dr_wx
        neg     r0
dr_wx:  mov     r1, r3
        cmpq    r1, 0
        bge     dr_wy
        neg     r1
dr_wy:  add     r0, r1
        cmpi    r0, 512
        bcc     dr_nx
        movi8   r0, 2
        st      r0, [r4+M_STATE]
        movi8   r0, SFX_ERROR
        movi8   r1, VOICE_B
        sys     SFX
        jmp     dr_next
dr_hunt:
        lda     r5, [dt]        ; speed: dt x (round + 3) / 8
        lda     r0, [round]
        addq    r0, 3
        mul     r5, r0
        shrq    r5, 3
        push    r2, r3
        cmpi    r2, 200         ; along x, unless it is close
        bgt     dr_xp
        cmpi    r2, -200
        bge     dr_y
        mov     r0, r5
        neg     r0
        bra     dr_xm
dr_xp:  mov     r0, r5
dr_xm:  ld      r1, [r4+M_X]
        add     r0, r1
        push    r0
        ld      r1, [r4+M_Y]
        call    blocked
        pop     r1
        cmpq    r0, 0
        bne     dr_y
        st      r1, [r4+M_X]
dr_y:   pop     r2, r3
        push    r2, r3
        cmpi    r3, 200
        bgt     dr_yp
        cmpi    r3, -200
        bge     dr_att
        mov     r0, r5
        neg     r0
        bra     dr_ym
dr_yp:  mov     r0, r5
dr_ym:  ld      r1, [r4+M_Y]
        add     r1, r0
        push    r1
        ld      r0, [r4+M_X]
        call    blocked
        pop     r1
        cmpq    r0, 0
        bne     dr_att
        st      r1, [r4+M_Y]
dr_att: pop     r2, r3          ; within 1.2 cells: it zaps every 50 frames
        cmpi    r2, 300
        bgt     dr_far
        cmpi    r2, -300
        blt     dr_far
        cmpi    r3, 300
        bgt     dr_far
        cmpi    r3, -300
        blt     dr_far
        ld      r0, [r4+M_T]
        cmpq    r0, 0
        beq     dr_zap
        dec     r0
        st      r0, [r4+M_T]
        bra     dr_next
dr_zap: movi8   r0, 50
        st      r0, [r4+M_T]
        call    zapped
        bra     dr_next
dr_far: movi8   r0, 20
        st      r0, [r4+M_T]
dr_next:
        addi    r4, MREC
        dec     r7
        beq     dr_done
        jmp     dr_l
dr_done:
        cmpq    r6, 0           ; all gone: the next round
        bne     dr_out
        call    next_round
dr_out: pop     r4, r5, r6, r7
        ret

; zapped: the player loses 10 health: a red flash of the whole palette, a sound, the LED.
zapped: push    r4, r5
        lda     r0, [health]
        addi    r0, -10
        sta     r0, [health]
        movi8   r0, 8
        sta     r0, [hurt]
        movi8   r0, 0
        movi    r1, pal_hurt
        movi    r2, 256
        sys     PALETTE
        movi8   r0, SFX_ERROR
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, LED_FLASH
        movi8   r1, 255
        movi8   r2, 0
        movi8   r3, 0
        movi    r4, 200
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        ret

; next_round: all drones are back, a round more; a message for a moment.
next_round:
        lda     r0, [round]
        inc     r0
        sta     r0, [round]
        call    spawn_all
        movi8   r0, SFX_POWER
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, 120
        sta     r0, [message]
        movi    r0, 0xFFFF
        sta     r0, [shown_k]
        ret

; ---- the view ----

; cast: the walls, one ray a column, into FB; the distances into ZBUF.
cast:   push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [cx]
        lda     r0, [posy]      ; the player's cell and where in it
        shrq    r0, 8
        shlq    r0, 5
        lda     r1, [posx]
        shrq    r1, 8
        add     r0, r1
        addi    r0, map
        sta     r0, [pmap]
        lda     r0, [posx]
        andi    r0, 255
        sta     r0, [fx]
        lda     r0, [posy]
        andi    r0, 255
        sta     r0, [fy]
c_col:  lda     r1, [cx]        ; the ray's direction
        shlq    r1, 1
        addi    r1, colang
        ld      r0, [r1]
        lda     r1, [ang]
        add     r0, r1
        sys     SINCOS          ; r0 = y part, r1 = x part (16384 = 1)
        sta     r0, [rdy]
        sta     r1, [rdx]
        movi8   r4, 1           ; x: step, distance between x lines, to the first one
        lda     r5, [fx]
        cmpq    r1, 0
        bge     c_xp
        neg     r1
        movi    r4, -1
        bra     c_xd
c_xp:   neg     r5
        addi    r5, 256
c_xd:   sta     r4, [stepx]
        shrq    r1, 4
        shlq    r1, 1
        addi    r1, recip
        ld      r1, [r1]
        sta     r1, [ddx]
        mov     r0, r5
        call    mul88
        sta     r0, [sdx]
        lda     r1, [rdy]       ; y the same way (a step is a row: 32)
        movi8   r4, MAP_W
        lda     r5, [fy]
        cmpq    r1, 0
        bge     c_yp
        neg     r1
        movi    r4, -MAP_W
        bra     c_yd
c_yp:   neg     r5
        addi    r5, 256
c_yd:   sta     r4, [stepy]
        shrq    r1, 4
        shlq    r1, 1
        addi    r1, recip
        ld      r1, [r1]
        sta     r1, [ddy]
        mov     r0, r5
        call    mul88
        mov     r2, r0
        lda     r0, [pmap]      ; DDA: always the nearer line next, until a wall
        lda     r1, [sdx]
        lda     r3, [ddx]
        lda     r4, [ddy]
dda:    cmp     r1, r2
        bcc     dda_y
        lda     r5, [stepx]
        add     r0, r5
        mov     r7, r1
        add     r1, r3
        bcc     dda_xc
        movi    r1, 0xFFFF
dda_xc: movi8   r6, 0
        ldb     r5, [r0]
        cmpq    r5, 0
        beq     dda
        bra     hit
dda_y:  lda     r5, [stepy]
        add     r0, r5
        mov     r7, r2
        add     r2, r4
        bcc     dda_yc
        movi    r2, 0xFFFF
dda_yc: movi8   r6, 1
        ldb     r5, [r0]
        cmpq    r5, 0
        beq     dda
hit:    sta     r5, [wall]      ; r6 side (0: an x line), r7 the distance along the ray
        sta     r6, [side]
        lda     r1, [cx]        ; straight distance (no fish-eye): x cos(column angle)
        shlq    r1, 1
        mov     r4, r1          ; r4 = 2 x column
        addi    r1, coscorr
        ld      r0, [r1]
        mov     r1, r7
        call    mul88
        cmpi8   r0, 24
        bcc     c_near
        movi8   r0, 24
c_near: mov     r1, r4
        addi    r1, ZBUF
        st      r0, [r1]
        mov     r5, r0          ; r5 = distance
        movi    r1, 20480       ; height = 80 x 256 / distance
        divu    r1, r0
        cmpq    r1, 0
        bne     c_h
        movi8   r1, 1
c_h:    sta     r1, [lineh]
        lda     r0, [rdy]       ; where on the wall: along y for an x line, else along x
        lda     r2, [posy]
        cmpq    r6, 0
        beq     c_wx
        lda     r0, [rdx]
        lda     r2, [posx]
c_wx:   sarq    r0, 6           ; -256..256
        movi8   r3, 0
        cmpq    r0, 0
        bge     c_wp
        neg     r0
        movi8   r3, 1
c_wp:   mov     r1, r7
        call    mul88           ; distance x |direction|
        cmpq    r3, 0
        beq     c_wa
        neg     r0
c_wa:   add     r0, r2
        shrq    r0, 3
        andi    r0, 31          ; texture column
        shlq    r0, 6
        lda     r1, [wall]      ; its address: walls + (wall - 1) x 2048 + column x 64
        dec     r1
        shlq    r1, 11
        add     r0, r1
        addi    r0, walls
        sta     r0, [texcol]
        shrq    r5, 10          ; shade: side + distance / 4 cells, up to 3
        add     r5, r6
        cmpq    r5, 3
        bls     c_sh
        movi8   r5, 3
c_sh:   movi    r0, 0x4040
        mul     r5, r0
        sta     r5, [shade]
        movi    r0, 8192        ; texture step a pixel (8.8): 32 x 256 / height
        lda     r1, [lineh]
        divu    r0, r1
        sta     r0, [tstep]
        lda     r1, [lineh]     ; top = 40 - height / 2
        shrq    r1, 1
        neg     r1
        addi    r1, VIEW_H // 2
        movi8   r5, 0           ; texture position
        movi8   r2, 0           ; y0
        cmpq    r1, 0
        bge     c_top
        mov     r5, r1          ; above the view: start inside the texture
        neg     r5
        mul     r5, r0
        bra     c_y1
c_top:  mov     r2, r1
c_y1:   lda     r3, [lineh]     ; y1 = top + height, up to 80
        add     r3, r1
        cmpi8   r3, VIEW_H
        ble     c_y1ok
        movi8   r3, VIEW_H
c_y1ok: sta     r3, [y1]
        mov     r1, r4          ; the pixel pointer: FB + 2 x column
        addi    r1, FB
        movi    r6, rows        ; ceiling
        cmpq    r2, 0
        beq     c_wall
        mov     r3, r2
c_ceil: ld      r0, [r6]
        st      r0, [r1]
        addq    r6, 2
        addi    r1, 320
        dbnz    r3, c_ceil
c_wall: lda     r3, [y1]        ; the wall: y0 .. y1
        sub     r3, r2
        lda     r4, [texcol]
        lda     r6, [shade]
        lda     r7, [tstep]
c_tex:  mov     r0, r5
        shrq    r0, 7
        andi    r0, 0x3E
        add     r0, r4
        ld      r0, [r0]
        or      r0, r6
        st      r0, [r1]
        addi    r1, 320
        add     r5, r7
        dbnz    r3, c_tex
        lda     r3, [y1]        ; the floor: y1 .. 79
        mov     r6, r3
        shlq    r6, 1
        addi    r6, rows
        neg     r3
        addi    r3, VIEW_H
        beq     c_next
c_flr:  ld      r0, [r6]
        st      r0, [r1]
        addq    r6, 2
        addi    r1, 320
        dbnz    r3, c_flr
c_next: lda     r0, [cx]
        inc     r0
        sta     r0, [cx]
        cmpi8   r0, VIEW_W
        bcc     c_done
        jmp     c_col
c_done: pop     r4, r5, r6, r7
        ret

; sprites: the drones into FB, far ones first, each column only where it is nearer than the
; wall. aim = the drone in the middle column, nearest (NONE: none).
sprites:
        push    r4, r5, r6, r7
        movi    r0, NONE
        sta     r0, [aim]
        movi8   r0, 0           ; the list of drones in front, with their depth
        sta     r0, [nvis]
        lda     r0, [ang]
        sys     SINCOS
        sta     r0, [vs]
        sta     r1, [vc]
        movi    r4, mons
        lda     r7, [nmon]
sp_l:   ld      r0, [r4+M_STATE]
        cmpq    r0, 0
        bne     sp_calc
        jmp     sp_n
sp_calc:
        ld      r5, [r4+M_X]    ; r5, r6 = dx, dy
        lda     r0, [posx]
        sub     r5, r0
        ld      r6, [r4+M_Y]
        lda     r0, [posy]
        sub     r6, r0
        mov     r0, r5          ; depth = (dx c + dy s) >> 14
        lda     r1, [vc]
        call    smul
        push    r0, r1
        mov     r0, r6
        lda     r1, [vs]
        call    smul
        pop     r2, r3
        add     r0, r2
        adc     r1, r3
        call    shr14
        cmpi    r0, 48
        bge     sp_front
        jmp     sp_n
sp_front:
        st      r0, [r4+M_DEPTH]
        mov     r0, r6          ; lateral = (dy c - dx s) >> 14
        lda     r1, [vc]
        call    smul
        push    r0, r1
        mov     r0, r5
        lda     r1, [vs]
        call    smul
        pop     r2, r3
        not     r0              ; - dx s
        not     r1
        addq    r0, 1
        bcc     sp_neg
        inc     r1
sp_neg: add     r0, r2
        adc     r1, r3
        call    shr14
        movi8   r1, 139         ; screen x = 80 + lateral x 139 / depth
        call    smul
        ld      r2, [r4+M_DEPTH]
        call    sdiv
        cmpi    r0, 1000
        bgt     sp_n
        cmpi    r0, -1000
        blt     sp_n
        addi    r0, VIEW_W // 2
        st      r0, [r4+M_SX]
        lda     r0, [nvis]      ; into the list, sorted far to near (insertion)
        mov     r1, r0
        inc     r1
        sta     r1, [nvis]
        shlq    r0, 1
        addi    r0, vis
sp_ins: cmpi    r0, vis
        beq     sp_put
        ld      r1, [r0-2]
        ld      r2, [r1+M_DEPTH]
        ld      r3, [r4+M_DEPTH]
        cmp     r2, r3
        bcc     sp_put          ; the one before is farther: here
        st      r1, [r0]
        addq    r0, -2
        bra     sp_ins
sp_put: st      r4, [r0]
sp_n:   addi    r4, MREC
        dec     r7
        beq     sp_draw
        jmp     sp_l
sp_draw:
        movi    r7, vis
sp_dl:  lda     r0, [nvis]
        shlq    r0, 1
        addi    r0, vis
        cmp     r7, r0
        bcc     sp_out
        ld      r4, [r7]
        call    draw_drone
        addq    r7, 2
        bra     sp_dl
sp_out: pop     r4, r5, r6, r7
        ret

; shr14: r0 = (r1:r0) >> 14 (signed, the low 16 bits).
shr14:  shrq    r0, 14
        shlq    r1, 2
        or      r0, r1
        ret

; draw_drone: the drone at r4 (depth and screen x worked out), scaled, behind nearer walls.
draw_drone:
        push    r4, r5, r6, r7
        movi    r0, 20480       ; size = 80 x 256 / depth
        ld      r1, [r4+M_DEPTH]
        divu    r0, r1
        cmpi    r0, 320
        bls     dd_sz
        movi    r0, 320
dd_sz:  sta     r0, [dsize]
        movi    r1, 8192        ; texture step (8.8)
        divu    r1, r0
        sta     r1, [dstep]
        ld      r1, [r4+M_DEPTH] ; shade by distance
        shrq    r1, 10
        cmpq    r1, 3
        bls     dd_sh
        movi8   r1, 3
dd_sh:  movi    r2, 0x4040
        mul     r1, r2
        sta     r1, [dshade]
        movi    r1, drone       ; the frame: hit (flash), bursting or still
        ld      r2, [r4+M_STATE]
        cmpq    r2, 3
        bne     dd_fl
        movi    r1, drone + 2048
        bra     dd_fr
dd_fl:  ld      r2, [r4+M_FLASH]
        cmpq    r2, 0
        beq     dd_fr
        movi    r1, drone + 1024
dd_fr:  sta     r1, [dframe]
        lda     r1, [dsize]     ; top row (signed) = 40 - size / 2 (+ a bob)
        shrq    r1, 1
        neg     r1
        addi    r1, VIEW_H // 2
        sta     r1, [dtop]
        ld      r5, [r4+M_SX]   ; first column = x - size / 2
        lda     r0, [dsize]
        shrq    r0, 1
        sub     r5, r0
        movi8   r6, 0           ; texture x (8.8)
        lda     r7, [dsize]     ; columns
dd_col: cmpi8   r5, VIEW_W      ; on the screen (unsigned: not negative)?
        bcs     ff0_1365
        jmp     dd_skip
ff0_1365:
        mov     r0, r5          ; nearer than the wall?
        shlq    r0, 1
        addi    r0, ZBUF
        ld      r0, [r0]
        ld      r1, [r4+M_DEPTH]
        cmp     r1, r0
        bcs     ff1_1374
        jmp     dd_skip
ff1_1374:
        ld      r0, [r4+M_STATE] ; seen: it starts hunting
        cmpq    r0, 1
        bne     dd_seen
        movi8   r0, 2
        st      r0, [r4+M_STATE]
dd_seen:
        cmpi8   r5, VIEW_W // 2  ; the middle column: the aim
        bne     dd_draw
        ld      r0, [r4+M_STATE]
        cmpq    r0, 3
        beq     dd_draw
        sta     r4, [aim]
dd_draw:
        push    r4, r5, r6, r7
        mov     r0, r6          ; the texture column
        shrq    r0, 8
        andi    r0, 31
        shlq    r0, 5
        lda     r4, [dframe]
        add     r4, r0
        mov     r1, r5          ; FB pointer for the top row
        shlq    r1, 1
        addi    r1, FB
        lda     r5, [dtop]
        movi8   r6, 0           ; texture y (8.8)
        lda     r7, [dsize]
        cmpq    r5, 0
        bge     dd_y0
        lda     r6, [dstep]     ; above the view: start lower in the texture
        mov     r0, r5
        neg     r0
        mul     r6, r0
        add     r7, r5          ; fewer rows
        movi8   r5, 0
dd_y0:  movi    r0, 320
        mov     r2, r5
        mul     r2, r0
        add     r1, r2
        mov     r0, r5          ; rows down to 80
        add     r0, r7
        cmpi8   r0, VIEW_H
        ble     dd_rows
        mov     r7, r5
        neg     r7
        addi    r7, VIEW_H
dd_rows:
        cmpq    r7, 0
        ble     dd_cdone
        lda     r2, [dshade]
        lda     r3, [dstep]
dd_px:  mov     r0, r6
        shrq    r0, 8
        andi    r0, 31
        add     r0, r4
        ldb     r0, [r0]
        cmpq    r0, 0
        beq     dd_clear
        mov     r5, r0
        shlq    r5, 8
        or      r0, r5
        or      r0, r2
        st      r0, [r1]
dd_clear:
        addi    r1, 320
        add     r6, r3
        dbnz    r7, dd_px
dd_cdone:
        pop     r4, r5, r6, r7
dd_skip:
        inc     r5
        lda     r0, [dstep]
        add     r6, r0
        dec     r7
        beq     dd_out
        jmp     dd_col
dd_out: pop     r4, r5, r6, r7
        ret

; show: the 80 rows to the GPU, each shown twice (BMP_COPY a row down).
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

; ---- the panel ----

; hud: the gun (sprites 0-3, the flash 4), the hurt palette going back, the numbers when they
; change, the player on the map, a message.
hud:    push    r4, r5, r6, r7
        lda     r0, [hurt]
        cmpq    r0, 0
        beq     hu_gun
        dec     r0
        sta     r0, [hurt]
        bne     hu_gun
        movi8   r0, 0
        movi    r1, pal
        movi    r2, 256
        sys     PALETTE
hu_gun: lda     r6, [recoil]    ; the gun: down a little after a shot
        cmpq    r6, 0
        beq     hu_g
        dec     r6
        sta     r6, [recoil]
hu_g:   addi    r6, 128
        movi8   r7, 0
hu_gs:  mov     r0, r7          ; sprite r7: pattern r7 + 1 at 144 + 16 (r7 & 1), r6 + 16 (r7 >> 1)
        mov     r1, r7
        andi    r1, 1
        shlq    r1, 4
        addi    r1, 144
        mov     r2, r7
        shrq    r2, 1
        shlq    r2, 4
        add     r2, r6
        mov     r3, r7
        inc     r3
        movi8   r4, SPR_GUN
        sys     SPRITE_SET
        inc     r7
        cmpq    r7, 4
        bcs     hu_gs
        movi8   r4, 0           ; the flash
        lda     r0, [flash]
        cmpq    r0, 0
        beq     hu_fl
        dec     r0
        sta     r0, [flash]
        movi8   r4, SPR_GUN
hu_fl:  movi8   r0, 4
        movi8   r1, 152
        movi8   r2, 114
        movi8   r3, 5
        sys     SPRITE_SET
        lda     r0, [health]    ; numbers
        lda     r1, [shown_hp]
        cmp     r0, r1
        beq     hu_k
        sta     r0, [shown_hp]
        movi    r1, 0x0003      ; green, yellow under 50, red under 25
        cmpi8   r0, 50
        bge     hu_hc
        movi    r1, 0x0005
        cmpi8   r0, 25
        bge     hu_hc
        movi    r1, 0x0002
hu_hc:  push    r0
        mov     r0, r1
        sys     COLOR
        pop     r0
        movi8   r1, 23
        call    num_at
hu_k:   lda     r0, [kills]
        lda     r1, [shown_k]
        cmp     r0, r1
        beq     hu_msg
        sta     r0, [shown_k]
        movi    r0, 0x0001
        sys     COLOR
        lda     r0, [kills]
        movi8   r1, 24
        call    num_at
        lda     r0, [round]
        movi8   r1, 25
        call    num_at
        lda     r0, [best]
        movi8   r1, 26
        call    num_at
        call    hide
hu_msg: lda     r0, [message]   ; "ROUND n" in the view for 2 s
        cmpq    r0, 0
        beq     hu_map
        dec     r0
        sta     r0, [message]
        movi    r1, 0x0005
        cmpq    r0, 0
        bne     hu_mc
        movi    r1, 0x0001
hu_mc:  mov     r0, r1
        sys     COLOR
        movi8   r0, 16
        movi8   r1, 6
        sys     LOCATE
        lda     r0, [message]
        cmpq    r0, 0
        beq     hu_mclr
        movi    r0, t_round
        sys     PRINT
        lda     r0, [round]
        movi8   r1, 0
        sys     PRINT_NUM
        bra     hu_mh
hu_mclr:
        movi    r0, t_blank
        sys     PRINT
hu_mh:  call    hide
hu_map: lda     r0, [posx]      ; the player on the map: 2 x 2, yellow
        shrq    r0, 7
        addi    r0, 249
        lda     r1, [posy]
        shrq    r1, 7
        addi    r1, 181
        lda     r2, [dot_x]
        cmp     r0, r2
        bne     hu_mv
        lda     r2, [dot_y]
        cmp     r1, r2
        beq     hu_out
hu_mv:  push    r0, r1
        lda     r0, [dot_x]     ; the old one: the map again under it
        cmpi    r0, NONE
        beq     hu_new
        lda     r1, [dot_y]
        call    map_px
        lda     r0, [dot_x]
        inc     r0
        lda     r1, [dot_y]
        call    map_px
        lda     r0, [dot_x]
        lda     r1, [dot_y]
        inc     r1
        call    map_px
        lda     r0, [dot_x]
        inc     r0
        lda     r1, [dot_y]
        inc     r1
        call    map_px
hu_new: pop     r0, r1
        sta     r0, [dot_x]
        sta     r1, [dot_y]
        movi8   r2, 2
        movi8   r3, 2
        movi8   r4, 5
        sys     BMP_FILL
hu_out: pop     r4, r5, r6, r7
        ret

; map_px: the map's pixel (r0, r1) drawn again from the map.
map_px: push    r4
        push    r0, r1
        addi    r0, -250
        shrq    r0, 1
        addi    r1, -182
        shrq    r1, 1
        shlq    r1, 5
        add     r0, r1
        addi    r0, map
        ldb     r0, [r0]
        addi    r0, mapcol
        ldb     r4, [r0]
mp_c:   pop     r0, r1
        movi8   r2, 1
        movi8   r3, 1
        sys     BMP_FILL
        pop     r4
        ret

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

; num_at: number r0 at column 8, row r1, with spaces after it.
num_at: push    r0
        movi8   r0, 8
        sys     LOCATE
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        ret

; count_fps: frames in the last second, in the panel.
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
        movi8   r0, 14
        movi8   r1, 28
        sys     LOCATE
        lda     r0, [frames]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_fps
        sys     PRINT
        call    hide
        movi8   r0, 0
        sta     r0, [frames]
cf_out: ret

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

game_over:
        push    r4, r5
        movi8   r0, SFX_DOWN
        movi8   r1, VOICE_B
        sys     SFX
        movi8   r0, 1
        sys     STOP
        movi8   r0, 0
        movi    r1, pal_hurt
        movi    r2, 256
        sys     PALETTE
        movi8   r0, 15
        movi8   r1, 8
        sys     LOCATE
        movi    r0, 0x1001
        sys     COLOR
        movi    r0, t_over
        sys     PRINT
        lda     r0, [demo]      ; the demo's drones don't count
        cmpq    r0, 0
        bne     go_wait
        lda     r0, [kills]
        lda     r1, [best]
        cmp     r0, r1
        bls     go_wait
        sta     r0, [best]
        movi8   r0, 0
        movi    r1, best
        movi8   r2, 2
        sys     SAVE_WRITE
        movi8   r0, 15
        movi8   r1, 10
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
        movi8   r4, 180
go_loop:
        sys     FRAME
        sys     KEY_GET
        cmpq    r1, 0
        beq     go_next
        cmpi8   r1, KEY_ESCAPE
        beq     go_quit
        cmpi8   r4, 120
        bcc     go_next
        movi8   r0, 0
        sta     r0, [demo]
        bra     go_done
go_next:
        dbnz    r4, go_loop
go_done:
        movi8   r0, 0
        movi    r1, pal
        movi    r2, 256
        sys     PALETTE
        pop     r4, r5
        ret
go_quit:
        jmp     quit

; ---- data ----

posx:       .word 0
posy:       .word 0
ang:        .word 0
dt:         .word 16
last_ms:    .word 0
health:     .word 100
kills:      .word 0
best:       .word 0
round:      .word 1
demo:       .word 1
restart:    .word 0
fire_cd:    .word 0
recoil:     .word 0
flash:      .word 0
hurt:       .word 0
message:    .word 0
aim:        .word NONE
wp:         .word 0
nmon:       .word 0
nvis:       .word 0
frames:     .word 0
second:     .word 0
shown_hp:   .word 0
shown_k:    .word 0
dot_x:      .word NONE
dot_y:      .word 0
cx:         .word 0
pmap:       .word 0
fx:         .word 0
fy:         .word 0
rdx:        .word 0
rdy:        .word 0
stepx:      .word 0
stepy:      .word 0
ddx:        .word 0
ddy:        .word 0
sdx:        .word 0
wall:       .word 0
side:       .word 0
lineh:      .word 0
texcol:     .word 0
shade:      .word 0
tstep:      .word 0
y1:         .word 0
vs:         .word 0
vc:         .word 0
dsize:      .word 0
dstep:      .word 0
dshade:     .word 0
dframe:     .word 0
dtop:       .word 0
timers:     .zero 8
vis:        .zero 2 * NMON_MAX
mons:       .zero MREC * NMON_MAX

; Actions (left, right, forward, back, step left, step right, shoot): two HID keys each.
mapcol:     .byte 57 + 192, 35, 45, 52, 58  ; the map's colours: floor, then each wall
acts:       .byte 0x50, 0x00, 0x4F, 0x00, 0x52, 0x1A, 0x51, 0x16, 0x04, 0x36, 0x07, 0x37
            .byte 0x2C, 0xE0

t_title:    .asciz "BUNKER"
t_labels:   .asciz "HEALTH"
            .asciz "DRONES"
            .asciz "ROUND"
            .asciz "BEST"
            .byte 0
t_help:     .asciz "Up/Down  walk"
            .asciz "<- ->    turn"
            .asciz "A D  step aside"
            .asciz "Space    shoot"
            .asciz "Esc      quit"
            .byte 0
t_demo:     .asciz "DEMO: the CPU"
            .asciz "walks the level."
            .asciz "Press a key"
            .asciz "to play!"
            .byte 0
t_pad:      .asciz "   "
t_fps:      .asciz " frames/s  "
t_round:    .asciz "ROUND "
t_blank:    .asciz "         "
t_over:     .asciz " ZAPPED! "
t_newbest:  .asciz "NEW BEST!"

; The bass line: an original tune, (note, ticks of 140 ms).
tune:   .byte   40, 2, 40, 2, 43, 2, 40, 2, 46, 2, 45, 2, 43, 2, 40, 2
        .byte   38, 2, 38, 2, 41, 2, 38, 2, 45, 2, 43, 2, 41, 2, 38, 2
        .byte   40, 2, 40, 2, 43, 2, 40, 2, 47, 2, 46, 2, 45, 2, 43, 2
        .byte   45, 4, 43, 4, 40, 8
TUNE_N = ($ - tune) // 2

; From tools/gen_bunker.py:
pal:        .incbin "bunker/pal.bin"
pal_hurt:   .incbin "bunker/pal_hurt.bin"
start_xy:   .incbin "bunker/start.bin"
monsters:   .incbin "bunker/monsters.bin"
path:       .incbin "bunker/path.bin"
colang:     .incbin "bunker/colang.bin"
coscorr:    .incbin "bunker/coscorr.bin"
rows:       .incbin "bunker/rows.bin"
recip:      .incbin "bunker/recip.bin"
gun:        .incbin "bunker/gun.bin"
map:        .incbin "bunker/map.bin"
drone:      .incbin "bunker/drone.bin"
walls:      .incbin "bunker/walls.bin"
image_end:
