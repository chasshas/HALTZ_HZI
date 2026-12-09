; MAZEGEN: two classic algorithms, step by step. First a maze is carved by a depth-first walk:
; from the room it is in, go to a random neighbour room not visited yet, knocking down the wall
; between; at a dead end go back (a stack of rooms; its depth is shown). Then the way through
; is found by a breadth-first search: a wave spreads from the start one step at a time (a queue;
; the colours show the distance), and when it reaches the goal the path is followed back.
; Then a new maze. The knob sets the speed. Space: skip ahead. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/mazegen.s
;   build-sim/hzsim tools/vm-examples/mazegen.hzp

        .title  "MAZEGEN"

GW         = 39             ; cells (odd: rooms at odd x, y; walls between)
GH         = 29
CS         = 8              ; pixels a cell
OX         = 4              ; the grid's top left
OY         = 0
NCELL      = GW * GH
GOAL       = (GH - 2) * GW + GW - 2
C_WALL     = 16 + 1 * 36 + 1 * 6 + 3 ; dark blue-grey (cube 1, 1, 3)
C_PASS     = 16             ; opaque black
C_HEAD     = 1
C_PATH     = 1
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
again:  call    carve
        call    solve
        call    trace
        movi8   r4, 150
ag_w:   sys     FRAME
        call    keys
        lda     r0, [skip]
        cmpq    r0, 0
        bne     ag_n
        dbnz    r4, ag_w
ag_n:   movi8   r0, 0
        sta     r0, [skip]
        bra     again

; speed: r0 = steps a frame from the knob (1-33), or many when skipping.
speed:  lda     r0, [skip]
        cmpq    r0, 0
        beq     sp_k
        movi    r0, 2000
        ret
sp_k:   sys     KNOB
        shrq    r0, 3
        inc     r0
        ret

; cell: draw cell index r0 in colour r1. Keeps r4-r7.
cell:   push    r4
        mov     r4, r1
        mov     r1, r0
        movi8   r2, GW
        divu    r1, r2          ; y
        mov     r3, r1
        mul     r3, r2
        sub     r0, r3          ; x
        shlq    r0, 3
        addi    r0, OX
        shlq    r1, 3
        addi    r1, OY
        movi8   r2, CS
        movi8   r3, CS
        sys     BMP_FILL
        pop     r4
        ret

; ---- carving ----

carve:  push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [skip]
        movi    r4, grid        ; all wall
        movi    r5, NCELL
cv_c:   movi8   r0, 0
        stb     r0, [r4]
        inc     r4
        dbnz    r5, cv_c
        movi8   r0, OX          ; drawn all wall
        movi8   r1, OY
        movi    r2, GW * CS
        movi8   r3, GH * CS
        movi8   r4, C_WALL
        sys     BMP_FILL
        movi8   r0, 0x01
        movi    r1, t_carve
        call    status
        movi    r6, stack       ; the stack: room indexes (words)
        movi8   r0, GW + 1      ; start: room (1, 1)
        st      r0, [r6]
        addq    r6, 2
        movi8   r1, 1
        addi    r0, grid
        stb     r1, [r0]
        movi8   r0, GW + 1
        movi8   r1, C_PASS
        call    cell
cv_frame:
        call    speed
        mov     r7, r0
cv_step:
        cmpi    r6, stack       ; empty: done
        bne     cv_go
        jmp     cv_done
cv_go:  ld      r4, [r6-2]      ; the room on top
        movi8   r5, 0           ; its unvisited neighbours (directions 0-3) into choices
        movi8   r3, 0
cv_dir: mov     r0, r3
        shlq    r0, 1
        addi    r0, steps2
        ld      r0, [r0]        ; offset two cells away
        add     r0, r4
        call    room_ok
        cmpq    r0, 0
        beq     cv_nd
        mov     r0, r5
        addi    r0, choices
        stb     r3, [r0]
        inc     r5
cv_nd:  inc     r3
        cmpq    r3, 3
        bls     cv_dir
        cmpq    r5, 0
        bne     cv_pick
        addq    r6, -2          ; a dead end: back
        mov     r0, r4          ; drawn as passage again (it was the head)
        movi8   r1, C_PASS
        call    cell
        cmpi    r6, stack
        beq     cv_next
        ld      r0, [r6-2]
        movi8   r1, C_HEAD
        call    cell
        bra     cv_next
cv_pick:
        sys     RANDOM
        modu    r0, r5
        addi    r0, choices
        ldb     r5, [r0]        ; r5 = the direction x 2 (cell keeps r4-r7)
        shlq    r5, 1
        mov     r0, r5
        addi    r0, steps1
        ld      r0, [r0]        ; the wall between
        add     r0, r4
        push    r0
        addi    r0, grid
        movi8   r1, 1
        stb     r1, [r0]
        pop     r0
        movi8   r1, C_PASS
        call    cell
        mov     r0, r4          ; the old room: passage
        movi8   r1, C_PASS
        call    cell
        mov     r0, r5
        addi    r0, steps2
        ld      r0, [r0]
        add     r0, r4          ; the new room: visited, pushed, white
        st      r0, [r6]
        addq    r6, 2
        push    r0
        addi    r0, grid
        movi8   r1, 1
        stb     r1, [r0]
        pop     r0
        movi8   r1, C_HEAD
        call    cell
        movi8   r0, 0           ; a click, higher for a deeper stack
        mov     r1, r6
        addi    r1, -stack
        shlq    r1, 1
        addi    r1, 200
        movi8   r2, 15
        sys     TONE
cv_next:
        dec     r7
        beq     cv_show
        jmp     cv_step
cv_show:
        mov     r0, r6          ; the stack's depth
        addi    r0, -stack
        shrq    r0, 1
        call    show_num
        sys     FRAME
        call    keys
        jmp     cv_frame
cv_done:
        pop     r4, r5, r6, r7
        ret

; room_ok: r0 = 1 if cell r0 (signed index) is a room inside the grid not carved yet.
; The rooms are at odd x and y, so going 2 from one lands on another or outside.
room_ok:
        cmpi    r0, NCELL       ; unsigned: negative too
        bcc     ro_no
        mov     r1, r0          ; x = 0 or GW - 1: outside (wrapped from the other edge)
        movi8   r2, GW
        modu    r1, r2
        cmpq    r1, 0
        beq     ro_no
        cmpi8   r1, GW - 1
        beq     ro_no
        addi    r0, grid
        ldb     r0, [r0]
        cmpq    r0, 0
        bne     ro_no
        movi8   r0, 1
        ret
ro_no:  movi8   r0, 0
        ret

; ---- solving ----

solve:  push    r4, r5, r6, r7
        movi    r4, dist        ; all unreached
        movi    r5, NCELL
sv_c:   movi    r0, 0xFFFF
        st      r0, [r4]
        addq    r4, 2
        dbnz    r5, sv_c
        movi8   r0, 0x0E
        movi    r1, t_solve
        call    status
        movi    r6, queue       ; head (r6) and tail (r7) of the queue
        mov     r7, r6
        movi8   r0, GW + 1
        st      r0, [r7]
        addq    r7, 2
        movi8   r1, 0
        movi    r2, dist + 2 * (GW + 1)
        st      r1, [r2]
sv_frame:
        call    speed
        sta     r0, [count]
sv_step:
        cmp     r6, r7
        bne     sv_go
        jmp     sv_done         ; (cannot happen: the goal is reachable)
sv_go:  ld      r4, [r6]        ; take a cell
        addq    r6, 2
        cmpi    r4, GOAL
        bne     sv_more
        jmp     sv_done
sv_more:
        mov     r0, r4          ; its distance
        shlq    r0, 1
        addi    r0, dist
        ld      r5, [r0]
        mov     r0, r4          ; colour by distance
        mov     r1, r5
        shrq    r1, 2
        andi    r1, 15
        addi    r1, rainbow
        ldb     r1, [r1]
        call    cell
        inc     r5
        movi8   r3, 0           ; open neighbours not reached: distance + 1, queued
sv_dir: mov     r0, r3
        shlq    r0, 1
        addi    r0, steps1
        ld      r0, [r0]
        add     r0, r4
        mov     r1, r0
        addi    r1, grid
        ldb     r1, [r1]
        cmpq    r1, 0
        beq     sv_nd
        mov     r1, r0
        shlq    r1, 1
        addi    r1, dist
        ld      r2, [r1]
        cmpi    r2, 0xFFFF
        bne     sv_nd
        st      r5, [r1]
        st      r0, [r7]
        addq    r7, 2
sv_nd:  inc     r3
        cmpq    r3, 3
        bls     sv_dir
        lda     r0, [count]
        dec     r0
        sta     r0, [count]
        beq     sv_show
        jmp     sv_step
sv_show:
        mov     r0, r5          ; the wave's distance now
        call    show_num
        sys     FRAME
        call    keys
        jmp     sv_frame
sv_done:
        pop     r4, r5, r6, r7
        ret

; trace: from the goal back to the start, always to a neighbour one step nearer.
trace:  push    r4, r5, r6
        movi8   r0, 0x05
        movi    r1, t_path
        call    status
        movi    r4, GOAL
        movi8   r6, 0           ; steps
tr_l:   mov     r0, r4
        movi8   r1, C_PATH
        call    cell
        inc     r6
        cmpi8   r4, GW + 1
        beq     tr_done
        mov     r0, r4
        shlq    r0, 1
        addi    r0, dist
        ld      r5, [r0]        ; my distance
        movi8   r3, 0
tr_dir: mov     r0, r3
        shlq    r0, 1
        addi    r0, steps1
        ld      r0, [r0]
        add     r0, r4
        mov     r1, r0
        shlq    r1, 1
        addi    r1, dist
        ld      r1, [r1]
        inc     r1
        cmp     r1, r5
        beq     tr_go
        inc     r3
        cmpq    r3, 3
        bls     tr_dir
        bra     tr_done         ; (cannot happen)
tr_go:  mov     r4, r0
        mov     r0, r6
        andi    r0, 1
        bne     tr_l
        mov     r0, r6          ; every second step: a frame, a note
        call    show_num
        movi8   r0, 1
        movi    r1, 400
        movi8   r2, 20
        sys     TONE
        sys     FRAME
        call    keys
        bra     tr_l
tr_done:
        mov     r0, r6
        call    show_num
        movi8   r0, 3
        movi8   r1, 0
        sys     SFX
        pop     r4, r5, r6
        ret

; ---- text ----

; status: the bottom row: text r1 in colour r0.
status: push    r1
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        pop     r0
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

; show_num: number r0 at the end of the bottom row.
show_num:
        push    r0
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 33
        movi8   r1, 29
        sys     LOCATE
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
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
        movi8   r0, 1
        sta     r0, [skip]
        bra     keys
ky_out: ret

skip:       .word 0
count:      .word 0
steps1:     .word 1, GW, -1, -GW
steps2:     .word 2, 2 * GW, -2, -2 * GW
choices:    .zero 4
rainbow:    .byte 196, 202, 208, 214, 220, 190, 154, 118, 82, 48, 51, 45, 39, 33, 93, 201
t_carve:    .asciz "CARVING: depth-first, stack depth"
t_solve:    .asciz "SOLVING: breadth-first, distance "
t_path:     .asciz "THE WAY: followed back, steps    "
t_pad:      .asciz "  "
grid:       .zero NCELL
dist:       .zero NCELL * 2
queue:      .zero NCELL * 2
stack:      .zero 2
