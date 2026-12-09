; STARS: flying through a field of 80 stars (the bitmap layer). Each star is a point in 3D;
; every frame it comes closer and is projected again (x * 64 / z), and a line is drawn from
; where it was to where it is now, so fast stars draw streaks. The old line is drawn again in
; black first. The knob sets the speed, Space is warp speed, the stick steers (the ship is a
; sprite). The bottom row counts the frames each second: turn the GPU module's speed knob
; down and watch them drop; the program waits for every frame. Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/stars.s
;   build-sim/hzsim tools/vm-examples/stars.hzp

        .title  "STARS"

N          = 80
REC        = 14             ; a star: x, y, z, then the line drawn: x0, y0, x1, y1
S_X        = 0
S_Y        = 2
S_Z        = 4
S_X0       = 6
S_Y0       = 8
S_X1       = 10
S_Y1       = 12
MAX_Z      = 512
MIN_Z      = 16
NONE       = 0x8000         ; no line drawn
LAYERS_BMP_SPR_TEXT = 0x0D
SPR_VISIBLE = 0x80
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_SPR_TEXT
        sys     LAYERS
        movi8   r0, 1
        movi    r1, ship
        sys     PATTERN_LOAD
        movi    r0, 0x000E
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        call    hide
        movi    r6, 160         ; the centre of the view
        movi8   r7, 120
        movi    r4, stars       ; a field of stars at every distance
        movi8   r5, N
init:   call    respawn
        sys     RANDOM
        movi    r1, MAX_Z - MIN_Z
        modu    r0, r1
        addi    r0, MIN_Z
        st      r0, [r4+S_Z]
        addi    r4, REC
        dbnz    r5, init
        sys     TIME_MS
        sta     r0, [second]

frame:  call    controls
        movi    r4, stars
        movi8   r5, N
star:   ld      r0, [r4+S_X0]   ; the old line goes
        cmpi    r0, NONE
        beq     moved
        ld      r1, [r4+S_Y0]
        ld      r2, [r4+S_X1]
        ld      r3, [r4+S_Y1]
        push    r4
        movi8   r4, 0
        sys     BMP_LINE
        pop     r4
moved:  ld      r0, [r4+S_Z]    ; closer
        lda     r1, [speed]
        sub     r0, r1
        cmpi    r0, MIN_Z
        bgt     alive
        call    respawn         ; passed us: a new star far away
        ld      r0, [r4+S_Z]
alive:  st      r0, [r4+S_Z]
        mov     r3, r0          ; brighter when near: grey 255 - z / 24
        movi8   r1, 24
        divu    r0, r1
        neg     r0
        addi    r0, 255
        sta     r0, [colour]
        ld      r0, [r4+S_X]    ; on the screen: centre + x * 64 / z
        shlq    r0, 6
        divs    r0, r3
        add     r0, r6
        ld      r1, [r4+S_Y]
        shlq    r1, 6
        divs    r1, r3
        add     r1, r7
        cmpi    r0, 320         ; off the screen (unsigned: negative too)?
        bcc     off
        cmpi    r1, 240
        bcc     off
        ld      r2, [r4+S_X0]   ; the line starts where it was (a new star: a dot)
        cmpi    r2, NONE
        bne     trail
        mov     r2, r0
        mov     r3, r1
        bra     draw
trail:  ld      r2, [r4+S_X1]
        ld      r3, [r4+S_Y1]
draw:   st      r2, [r4+S_X0]
        st      r3, [r4+S_Y0]
        st      r0, [r4+S_X1]
        st      r1, [r4+S_Y1]
        push    r0, r1          ; from (x0, y0) to (x1, y1), exactly as the erase will go: a
        mov     r0, r2          ; line drawn the other way may not hit the same pixels
        mov     r1, r3
        pop     r2, r3
        push    r4
        lda     r4, [colour]
        sys     BMP_LINE
        pop     r4
        bra     next
off:    movi    r0, NONE        ; gone: a new star next frame
        st      r0, [r4+S_X0]
        movi8   r0, 0
        st      r0, [r4+S_Z]
next:   addi    r4, REC
        dec     r5
        beq     drawn
        jmp     star
drawn:
        sys     FRAME
        call    count_fps
        jmp     frame

; respawn: the star at r4 starts far away at a random place.
respawn:
        sys     RANDOM
        movi    r1, 1023
        modu    r0, r1
        addi    r0, -511
        st      r0, [r4+S_X]
        sys     RANDOM
        movi    r1, 767
        modu    r0, r1
        addi    r0, -383
        st      r0, [r4+S_Y]
        sys     RANDOM
        andi    r0, 63
        neg     r0
        addi    r0, MAX_Z
        st      r0, [r4+S_Z]
        movi    r0, NONE
        st      r0, [r4+S_X0]
        ret

; controls: keys, knob (speed), stick (steer, the ship).
controls:
        sys     KEY_GET
        cmpq    r1, 0
        beq     c_knob
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        cmpi8   r1, KEY_SPACE
        bne     controls
        lda     r0, [warp]
        xori    r0, 1
        sta     r0, [warp]
        movi8   r0, 7           ; power-up sound for warp
        movi8   r1, 1
        sys     SFX
        bra     controls
c_knob: sys     KNOB            ; speed = 2 + knob / 16, three times that at warp
        shrq    r0, 4
        addq    r0, 2
        lda     r1, [warp]
        cmpq    r1, 0
        beq     c_speed
        mov     r1, r0
        shlq    r0, 1
        add     r0, r1
c_speed:
        sta     r0, [speed]
        sys     STICK           ; the centre moves against the stick, an eighth a frame
        push    r1
        mov     r2, r0
        movi8   r1, 10
        divs    r0, r1
        neg     r0
        addi    r0, 160
        sub     r0, r6
        sarq    r0, 3
        add     r6, r0
        pop     r1
        mov     r0, r1
        movi8   r1, 10
        divs    r0, r1
        addi    r0, 120
        sub     r0, r7
        sarq    r0, 3
        add     r7, r0
        mov     r1, r2          ; the ship: x = 152 + stick x / 25
        movi8   r0, 25
        divs    r1, r0
        addi    r1, 152
        push    r4
        movi8   r0, 0
        movi8   r2, 210
        movi8   r3, 1
        movi8   r4, SPR_VISIBLE
        sys     SPRITE_SET
        pop     r4
        ret

quit:   movi8   r0, 0
        sys     EXIT

; count_fps: frames in the last second, on the bottom row.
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
        movi8   r0, 1
        movi8   r1, 29
        sys     LOCATE
        movi    r0, 0x0009
        sys     COLOR
        lda     r0, [frames]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, fps_text
        sys     PRINT
        call    hide
        movi8   r0, 0
        sta     r0, [frames]
cf_out: ret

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

speed:      .word 2
warp:       .word 0
colour:     .word 0
frames:     .word 0
second:     .word 0
title_text: .asciz " STARS  knob: speed  Space: warp  Esc"
fps_text:   .asciz " frames a second  "

; 16 x 16, bank 0: W white, b light blue, g light grey, R red, O orange, Y yellow
ship:
        .byte   0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00   ; .......WW.......
        .byte   0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00   ; .......WW.......
        .byte   0x00, 0x00, 0x00, 0x1E, 0xE1, 0x00, 0x00, 0x00   ; ......WbbW......
        .byte   0x00, 0x00, 0x00, 0x1E, 0xE1, 0x00, 0x00, 0x00   ; ......WbbW......
        .byte   0x00, 0x00, 0x01, 0x1E, 0xE1, 0x10, 0x00, 0x00   ; .....WWbbWW.....
        .byte   0x00, 0x00, 0x01, 0x99, 0x99, 0x10, 0x00, 0x00   ; .....WggggW.....
        .byte   0x00, 0x00, 0x19, 0x99, 0x99, 0x91, 0x00, 0x00   ; ....WggggggW....
        .byte   0x00, 0x01, 0x99, 0x19, 0x91, 0x99, 0x10, 0x00   ; ...WggWggWggW...
        .byte   0x00, 0x19, 0x91, 0x19, 0x91, 0x19, 0x91, 0x00   ; ..WggWWggWWggW..
        .byte   0x01, 0x99, 0x11, 0x09, 0x90, 0x11, 0x99, 0x10   ; .WggWW.gg.WWggW.
        .byte   0x19, 0x91, 0x10, 0x09, 0x90, 0x01, 0x19, 0x91   ; WggWW..gg..WWggW
        .byte   0x19, 0x11, 0x00, 0x09, 0x90, 0x00, 0x11, 0x91   ; WgWW...gg...WWgW
        .byte   0x11, 0x00, 0x00, 0x29, 0x92, 0x00, 0x00, 0x11   ; WW....RggR....WW
        .byte   0x00, 0x00, 0x00, 0x2A, 0xA2, 0x00, 0x00, 0x00   ; ......ROOR......
        .byte   0x00, 0x00, 0x00, 0x05, 0x50, 0x00, 0x00, 0x00   ; .......YY.......
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00   ; ................

stars:  .zero   N * REC
