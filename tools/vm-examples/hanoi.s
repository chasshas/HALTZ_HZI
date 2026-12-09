; HANOI: the Towers of Hanoi, solved by a recursive subroutine that really calls itself:
;   move n discs from A to C = move n - 1 from A to B, the big one from A to C, n - 1 from B to C
; The panel shows the moves (2^n - 1 in all) and how deep the calls go now: the stack, read
; with GETSP. Each move is animated (BMP_FILL) with a tone for the disc's size. 3 discs first,
; one more each time, up to 8 (255 moves). The knob sets the speed. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/hanoi.s
;   build-sim/hzsim tools/vm-examples/hanoi.hzp

        .title  "HANOI"

BASE_Y     = 208            ; the top of the base
DISC_H     = 12
LIFT_Y     = 40             ; discs travel at this height
POLE_W     = 6
POLE_TOP   = 92
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        getsp   r0
        sta     r0, [sp0]
        movi8   r0, 3
        sta     r0, [ndisc]
again:  call    setup
        lda     r0, [ndisc]
        movi8   r1, 0
        movi8   r2, 2
        movi8   r3, 1
        call    hanoi
        call    finished
        lda     r0, [ndisc]
        inc     r0
        cmpi8   r0, 8
        bls     ag_n
        movi8   r0, 3
ag_n:   sta     r0, [ndisc]
        bra     again

; hanoi: moves r0 discs from pole r1 to pole r2, using pole r3.
hanoi:  cmpq    r0, 0
        bne     hn_go
        ret
hn_go:  push    r4, r5, r6, r7
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
        mov     r7, r3
        call    depth           ; show how deep we are
        mov     r0, r4          ; n - 1 from "from" to "via"
        dec     r0
        mov     r1, r5
        mov     r2, r7
        mov     r3, r6
        call    hanoi
        mov     r0, r5          ; the big one
        mov     r1, r6
        call    move
        mov     r0, r4          ; n - 1 from "via" to "to"
        dec     r0
        mov     r1, r7
        mov     r2, r6
        mov     r3, r5
        call    hanoi
        pop     r4, r5, r6, r7
        ret

; setup: the poles, the base, all discs on pole 0.
setup:  push    r4, r5
        movi8   r0, 0
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 16
        sys     BMP_FILL
        movi8   r0, 10          ; the base
        movi8   r1, BASE_Y
        movi    r2, 300
        movi8   r3, 8
        movi8   r4, 11
        sys     BMP_FILL
        movi8   r5, 0
su_p:   mov     r0, r5          ; the poles
        call    pole
        inc     r5
        cmpq    r5, 3
        bcs     su_p
        movi    r0, heights     ; heights 0
        movi8   r1, 0
        st      r1, [r0]
        stb     r1, [r0+2]
        lda     r5, [ndisc]     ; discs n .. 1 on pole 0 (stacks: 9 bytes a pole)
        stba    r5, [heights]
        movi    r4, stacks
su_d:   stb     r5, [r4]
        inc     r4
        dbnz    r5, su_d
        lda     r5, [ndisc]     ; draw them
        movi8   r4, 0
su_dd:  mov     r0, r4
        addi    r0, stacks
        ldb     r0, [r0]
        movi8   r1, 0
        call    disc_x
        mov     r2, r0
        mov     r0, r4
        call    level_y
        mov     r1, r0
        mov     r0, r4
        addi    r0, stacks
        ldb     r0, [r0]
        call    disc
        inc     r4
        dbnz    r5, su_dd
        movi8   r0, 0
        sta     r0, [moves]
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        lda     r0, [ndisc]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_discs
        sys     PRINT
        lda     r0, [ndisc]     ; 2^n - 1
        movi8   r1, 1
        shl     r1, r0
        dec     r1
        mov     r0, r1
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_moves
        sys     PRINT
        call    stats
        pop     r4, r5
        ret

; pole: pole r0 drawn (from POLE_TOP to the base).
pole:   push    r4
        call    pole_x
        addi    r0, -(POLE_W // 2)
        movi8   r1, POLE_TOP
        movi8   r2, POLE_W
        movi8   r3, BASE_Y - POLE_TOP
        movi8   r4, 11
        sys     BMP_FILL
        pop     r4
        ret

; pole_x: r0 = the x of pole r0's middle. Keeps r1-r7.
pole_x: push    r1
        movi8   r1, 100
        mul     r0, r1
        addi    r0, 60
        pop     r1
        ret

; level_y: r0 = the top y of a disc at level r0 (0 = on the base).
level_y:
        inc     r0
        movi8   r1, DISC_H
        mul     r0, r1
        neg     r0
        addi    r0, BASE_Y
        ret

; disc_x: r0 = the left x of disc r0 on pole r1 (width 14 + 10 x size).
disc_x: push    r2
        mov     r2, r0
        mov     r0, r1
        call    pole_x
        movi8   r1, 5
        mul     r2, r1
        addq    r2, 7
        sub     r0, r2
        pop     r2
        ret

; disc: disc r0 drawn with its left side at r2, top at r1, in its colour.
disc:   push    r4
        push    r0
        mov     r4, r0          ; colour by size
        addi    r4, colours - 1
        ldb     r4, [r4]
        movi8   r3, 10          ; width
        mul     r0, r3
        addi    r0, 14
        mov     r3, r0
        mov     r0, r2
        mov     r2, r3
        movi8   r3, DISC_H - 1
        sys     BMP_FILL
        pop     r0
        pop     r4
        ret

; undisc: clears where disc r0 is (left r2, top r1); a pole there is drawn again.
undisc: push    r4, r5, r6, r7
        movi8   r3, 10
        mul     r0, r3
        addi    r0, 14
        mov     r5, r0          ; width
        mov     r6, r1          ; top
        mov     r7, r2          ; left
        mov     r0, r7
        mov     r1, r6
        mov     r2, r5
        movi8   r3, DISC_H - 1
        movi8   r4, 16
        sys     BMP_FILL
        movi8   r4, 0           ; the poles behind it
un_p:   mov     r0, r4
        call    pole_x
        addi    r0, -(POLE_W // 2)
        mov     r3, r7          ; overlap in x?
        add     r3, r5
        cmp     r0, r3
        bge     un_n
        mov     r3, r0
        addq    r3, POLE_W
        cmp     r3, r7
        ble     un_n
        mov     r3, r6          ; and below the pole's top?
        addi    r3, DISC_H - 1
        cmpi8   r3, POLE_TOP
        ble     un_n
        mov     r1, r6          ; from max(top, POLE_TOP) to the disc's bottom
        cmpi8   r1, POLE_TOP
        bge     un_y
        movi8   r1, POLE_TOP
un_y:   sub     r3, r1
        movi8   r2, POLE_W
        push    r4
        movi8   r4, 11
        sys     BMP_FILL
        pop     r4
un_n:   inc     r4
        cmpq    r4, 3
        bcs     un_p
        pop     r4, r5, r6, r7
        ret

; move: the top disc of pole r0 goes to pole r1: up, across, down.
move:   push    r4, r5, r6, r7
        mov     r6, r0          ; from
        mov     r7, r1          ; to
        mov     r0, r6          ; take it: its size, its level
        addi    r0, heights
        ldb     r1, [r0]
        dec     r1
        stb     r1, [r0]
        sta     r1, [lvl]
        mov     r0, r6
        movi8   r2, 9
        mul     r0, r2
        add     r0, r1
        addi    r0, stacks
        ldb     r4, [r0]        ; r4 = size
        mov     r0, r4          ; a tone: bigger disc, lower
        movi8   r1, 40
        mul     r0, r1
        neg     r0
        addi    r0, 900
        mov     r1, r0
        movi8   r0, 0
        movi8   r2, 90
        sys     TONE
        lda     r0, [lvl]       ; where it is: x, y
        call    level_y
        mov     r5, r0          ; y
        mov     r0, r4
        mov     r1, r6
        call    disc_x
        sta     r0, [dx]
        mov     r0, r7          ; where it goes: level = height of "to"
        addi    r0, heights
        ldb     r0, [r0]
        sta     r0, [lvl]
        call    level_y
        sta     r0, [ty]
        mov     r0, r4
        mov     r1, r7
        call    disc_x
        sta     r0, [tx]
mv_up:  cmpi8   r5, LIFT_Y      ; up
        ble     mv_across
        call    speed
        mov     r3, r5
        sub     r3, r0
        cmpi8   r3, LIFT_Y
        bge     mv_u2
        movi8   r3, LIFT_Y
mv_u2:  push    r3
        mov     r0, r4
        mov     r1, r5
        lda     r2, [dx]
        call    undisc
        pop     r5
        mov     r0, r4
        mov     r1, r5
        lda     r2, [dx]
        call    disc
        sys     FRAME
        call    keys
        bra     mv_up
mv_across:
        lda     r0, [dx]        ; across
        lda     r1, [tx]
        cmp     r0, r1
        beq     mv_down
        call    speed
        shlq    r0, 1
        mov     r3, r0
        lda     r0, [dx]
        lda     r1, [tx]
        mov     r2, r1
        sub     r2, r0          ; distance left (signed)
        bpl     mv_ap
        neg     r3
        cmp     r2, r3
        bge     mv_end
        bra     mv_step
mv_ap:  cmp     r2, r3
        ble     mv_end
mv_step:
        add     r0, r3
        bra     mv_at
mv_end: mov     r0, r1
mv_at:  push    r0
        mov     r0, r4
        mov     r1, r5
        lda     r2, [dx]
        call    undisc
        pop     r0
        sta     r0, [dx]
        mov     r2, r0
        mov     r0, r4
        mov     r1, r5
        call    disc
        sys     FRAME
        call    keys
        bra     mv_across
mv_down:
        lda     r1, [ty]        ; down
        cmp     r5, r1
        bge     mv_done
        call    speed
        mov     r3, r5
        add     r3, r0
        lda     r1, [ty]
        cmp     r3, r1
        ble     mv_d2
        mov     r3, r1
mv_d2:  push    r3
        mov     r0, r4
        mov     r1, r5
        lda     r2, [dx]
        call    undisc
        pop     r5
        mov     r0, r4
        mov     r1, r5
        lda     r2, [dx]
        call    disc
        sys     FRAME
        call    keys
        bra     mv_down
mv_done:
        mov     r0, r7          ; put it on "to"
        addi    r0, heights
        ldb     r1, [r0]
        inc     r1
        stb     r1, [r0]
        dec     r1
        mov     r0, r7
        movi8   r2, 9
        mul     r0, r2
        add     r0, r1
        addi    r0, stacks
        stb     r4, [r0]
        lda     r0, [moves]
        inc     r0
        sta     r0, [moves]
        call    stats
        pop     r4, r5, r6, r7
        ret

; speed: r0 = pixels a frame from the knob (2-17).
speed:  sys     KNOB
        shrq    r0, 4
        addq    r0, 2
        ret

; depth: how many hanoi calls are open now (from the stack pointer: 10 bytes a call).
depth:  getsp   r0
        lda     r1, [sp0]
        sub     r1, r0
        movi8   r0, 10
        divu    r1, r0
        sta     r1, [calls]
        ret

; stats: moves and depth.
stats:  movi    r0, 0x1001
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 3
        sys     LOCATE
        movi    r0, t_done
        sys     PRINT
        lda     r0, [moves]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_depth
        sys     PRINT
        lda     r0, [calls]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        movi8   r0, 1           ; a bar: one block per open call
        movi8   r1, 4
        sys     LOCATE
        movi    r0, 0x1006
        sys     COLOR
        lda     r1, [calls]
        movi8   r2, 12
st_bar: cmpq    r2, 0
        beq     st_end
        movi8   r0, 0x8B        ; a full block
        cmpq    r1, 0
        bne     st_put
        movi8   r0, ' '
st_put: push    r1, r2
        sys     PUTC
        pop     r1, r2
        cmpq    r1, 0
        beq     st_nx
        dec     r1
st_nx:  dec     r2
        bra     st_bar
st_end: movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

; finished: a little tune and a pause.
finished:
        push    r4
        movi8   r0, 0
        movi8   r1, 1
        movi8   r2, 120
        movi    r3, fanfare
        movi8   r4, 4
        sys     NOTES
        pop     r4
        movi8   r4, 150
fn_w:   sys     FRAME
        call    keys
        dbnz    r4, fn_w
        ret

; keys: Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     ky_out
        cmpi8   r1, KEY_ESCAPE
        bne     keys
        movi8   r0, 0
        sys     EXIT
ky_out: ret

sp0:        .word 0
ndisc:      .word 3
moves:      .word 0
calls:      .word 0
lvl:        .word 0
dx:         .word 0
tx:         .word 0
ty:         .word 0
heights:    .byte 0, 0, 0, 0
stacks:     .zero 27
colours:    .byte 196, 208, 226, 46, 51, 33, 129, 201
fanfare:    .byte 72, 2, 76, 2, 79, 2, 84, 6
t_title:    .asciz "TOWERS OF HANOI  "
t_discs:    .asciz " discs, "
t_moves:    .asciz " moves"
t_done:     .asciz "moves "
t_depth:    .asciz "   calls open "
t_pad:      .asciz "  "
