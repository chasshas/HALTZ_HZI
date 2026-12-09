; FIRE: the demo-scene fire. A field of 80 x 61 heat values; the bottom row is fed with random
; embers, and every frame each cell becomes the average of the three cells below it and the
; one under those, a little cooler: the heat rises and flickers. 64 heat levels are 64 colours
; (black, red, orange, yellow, white). Each cell is 4 x 4 pixels: one row of 320 bytes, then
; BMP_COPY twice. About 100,000 instructions and 60 rows a frame.
; Space: the letters HZI+ burn too. The knob: how much fuel. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/fire.s
;   build-sim/hzsim tools/vm-examples/fire.hzp

        .title  "FIRE"

FW         = 82             ; 80 cells and a cold cell on each side
FH         = 62             ; 60 rows on the screen, 2 rows of embers below
FIRST      = 64             ; palette entries 64-127: heat 0-63
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        call    colours
        movi8   r0, FIRST
        movi    r1, pal
        movi8   r2, 64
        sys     PALETTE
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi    r0, 0x000A
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        sys     RANDOM
        sta     r0, [seed]

frame:  call    keys
        call    feed
        lda     r0, [letters]
        cmpq    r0, 0
        beq     fr_go
        call    burn_letters
fr_go:  call    spread
        call    draw
        sys     FRAME
        jmp     frame

; rnd: r0 = the next number of a quick generator (xorshift). Keeps r1-r7.
rnd:    push    r1
        lda     r0, [seed]
        mov     r1, r0
        shlq    r1, 7
        xor     r0, r1
        mov     r1, r0
        shrq    r1, 9
        xor     r0, r1
        mov     r1, r0
        shlq    r1, 8
        xor     r0, r1
        sta     r0, [seed]
        pop     r1
        ret

; feed: the two bottom rows: embers, hot or out; more of them with the knob.
feed:   push    r4, r5, r6
        sys     KNOB            ; chance of a hot ember: (knob + 64) / 320
        addi    r0, 64
        shlq    r0, 2
        movi8   r1, 5
        divu    r0, r1
        sta     r0, [fuel]
        movi    r4, heat + (FH - 2) * FW + 1
        movi8   r5, 80
fd_l:   call    rnd
        andi    r0, 0xFF            ; hot if below the fuel (out of 256)
        movi8   r6, 0
        lda     r1, [fuel]
        cmp     r0, r1
        bcc     fd_set
        movi8   r6, 63
fd_set: stb     r6, [r4]
        stb     r6, [r4+FW]
        inc     r4
        dbnz    r5, fd_l
        pop     r4, r5, r6
        ret

; spread: each cell (top first) = (three below + the one under them - 7) / 4.
spread: push    r4, r5, r6, r7
        movi    r4, heat + 1    ; the cell
        movi8   r6, FH - 2      ; rows
sp_row: movi8   r5, 80
sp_c:   ldb     r0, [r4+FW-1]
        ldb     r1, [r4+FW]
        add     r0, r1
        ldb     r1, [r4+FW+1]
        add     r0, r1
        mov     r1, r4          ; two rows down: beyond an RRO offset
        addi    r1, 2 * FW
        ldb     r1, [r1]
        add     r0, r1
        addi    r0, -7          ; the average, 1.75 cooler
        bpl     sp_sh
        movi8   r0, 0
sp_sh:  shrq    r0, 2
sp_st:  stb     r0, [r4]
        inc     r4
        dbnz    r5, sp_c
        addq    r4, 2
        dbnz    r6, sp_row
        pop     r4, r5, r6, r7
        ret

; draw: 60 rows, each cell 4 pixels wide (two words), the row shown 4 times.
draw:   push    r4, r5, r6, r7
        movi    r4, heat + 1
        movi8   r5, 0           ; screen y
dw_row: movi    r6, line
        movi8   r7, 80
dw_c:   ldb     r0, [r4]
        addi    r0, FIRST
        mov     r1, r0
        shlq    r1, 8
        or      r0, r1
        st      r0, [r6]
        st      r0, [r6+2]
        addq    r6, 4
        inc     r4
        dbnz    r7, dw_c
        addq    r4, 2
        push    r4
        movi8   r0, 0
        mov     r1, r5
        movi    r2, line
        movi    r3, 320
        sys     BMP_PIXELS
        movi8   r0, 0           ; row y to y + 1
        mov     r1, r5
        movi    r2, 320
        movi8   r3, 1
        movi8   r4, 0
        push    r5
        inc     r5
        sys     BMP_COPY
        pop     r5
        movi8   r0, 0           ; rows y, y + 1 to y + 2, y + 3
        mov     r1, r5
        movi    r2, 320
        movi8   r3, 2
        movi8   r4, 0
        push    r5
        addq    r5, 2
        sys     BMP_COPY
        pop     r5
        pop     r4
        addq    r5, 4
        cmpi8   r5, 240
        bcs     dw_row
        pop     r4, r5, r6, r7
        ret

; burn_letters: the cells of H Z I + (8 x 8 glyphs at 2 x 2 cells) near the bottom made hot.
burn_letters:
        push    r4, r5, r6, r7
        movi    r4, glyphs
        movi8   r7, 0           ; letter
bl_let: movi8   r6, 0           ; glyph row
bl_row: ldb     r5, [r4]
        movi8   r3, 0           ; glyph column
bl_col: mov     r0, r5
        shlq    r0, 1
        mov     r5, r0
        andi    r0, 0x100
        beq     bl_next
        mov     r0, r6          ; cell: row 38 + 2 gy, column 9 + 17 letter + 2 gx
        shlq    r0, 1
        addi    r0, 38
        movi8   r1, FW
        mul     r0, r1
        mov     r1, r7
        movi8   r2, 17
        mul     r1, r2
        add     r0, r1
        mov     r1, r3
        shlq    r1, 1
        add     r0, r1
        addi    r0, heat + 10
        movi8   r1, 63
        stb     r1, [r0]
        stb     r1, [r0+1]
        stb     r1, [r0+FW]
        stb     r1, [r0+FW+1]
bl_next:
        inc     r3
        cmpq    r3, 7
        bls     bl_col
        inc     r4
        inc     r6
        cmpq    r6, 7
        bls     bl_row
        inc     r7
        cmpq    r7, 3
        bls     bl_let
        pop     r4, r5, r6, r7
        ret

; colours: the 64 heat colours: black, red, orange, yellow, white (RGB565 into pal).
colours:
        push    r4, r5
        movi    r4, pal
        movi8   r5, 0
co_l:   mov     r0, r5          ; red: 0-31 over heat 0-21
        movi8   r1, 3
        mul     r0, r1
        shrq    r0, 1
        cmpi8   r0, 31
        bls     co_r
        movi8   r0, 31
co_r:   shlq    r0, 11
        mov     r2, r0
        mov     r0, r5          ; green: from heat 16, 0-63 by 42
        addi    r0, -16
        bpl     co_g
        movi8   r0, 0
co_g:   movi8   r1, 3
        mul     r0, r1
        shrq    r0, 1
        cmpi8   r0, 63
        bls     co_g2
        movi8   r0, 63
co_g2:  shlq    r0, 5
        or      r2, r0
        mov     r0, r5          ; blue: from heat 40, 0-31
        addi    r0, -40
        bpl     co_b
        movi8   r0, 0
co_b:   mov     r1, r0
        add     r0, r1
        cmpi8   r0, 31
        bls     co_b2
        movi8   r0, 31
co_b2:  or      r2, r0
        st      r2, [r4]
        addq    r4, 2
        inc     r5
        cmpi8   r5, 64
        bcs     co_l
        pop     r4, r5
        ret

; keys: Space: the letters on / off; Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     ky_out
        cmpi8   r1, KEY_ESCAPE
        bne     ky_sp
        movi8   r0, 0
        sys     EXIT
ky_sp:  cmpi8   r1, KEY_SPACE
        bne     keys
        lda     r0, [letters]
        xori    r0, 1
        sta     r0, [letters]
        bra     keys
ky_out: ret

seed:       .word 1
fuel:       .word 0
letters:    .word 1
t_title:    .asciz "FIRE  Space: letters  knob: fuel"
; H, Z, I, + (8 x 8, the top row first, bit 7 on the left)
glyphs:     .byte 0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00
            .byte 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00
            .byte 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00
            .byte 0x00, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x00, 0x00
pal:        .zero 128
line:       .zero 320
heat:       .zero FW * (FH + 1)
