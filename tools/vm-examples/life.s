; LIFE: John Conway's Game of Life on a 64 x 46 board (the bitmap layer, 5 x 5 pixels a
; cell). Each generation counts the 8 neighbours of all 2944 cells (a 66 x 48 board with a
; dead border, so every neighbour is one LDB [r4+off] away) and draws only the cells that
; change. When the board settles (the number of cells repeats for 3 s) or after 2000
; generations it starts again from a new random board. Space or the stick button: a new
; board now. Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/life.s
;   build-sim/hzsim tools/vm-examples/life.hzp

        .title  "LIFE"

COLS       = 64
ROWS       = 46
STRIDE     = COLS + 2       ; a row with its two border cells
SIZE       = STRIDE * (ROWS + 2)
Y0         = 10             ; the board starts below the text row
CELL_COLOUR = 13            ; light green
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C
MAX_GEN    = 2000

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        movi8   r0, 30
        movi8   r1, 0
        sys     LOCATE
        movi    r0, 0x000E
        sys     COLOR
        movi    r0, help_text
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR

new_board:
        call    seed
        movi8   r0, 2           ; a rising sound for a new board
        movi8   r1, 1
        sys     SFX

generation:
        call    step
        lda     r0, [gen]
        inc     r0
        sta     r0, [gen]
        call    status
        sys     FRAME
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     stick
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        cmpi8   r1, KEY_SPACE
        beq     new_board
        bra     keys
stick:  sys     STICK           ; r2 = buttons
        lda     r0, [old_buttons]
        sta     r2, [old_buttons]
        not     r0
        and     r0, r2
        andi    r0, 1
        bne     new_board
        ; settled? the population repeats (still lifes, blinkers) for 180 generations
        lda     r0, [cells]
        lda     r1, [cells_2]
        lda     r2, [cells_1]
        sta     r2, [cells_2]
        sta     r0, [cells_1]
        cmp     r0, r1
        bne     moving
        lda     r0, [stale]
        inc     r0
        sta     r0, [stale]
        cmpi8   r0, 180
        bcc     new_board
        bra     limit
moving: movi8   r0, 0
        sta     r0, [stale]
limit:  lda     r0, [gen]
        cmpi    r0, MAX_GEN
        bcc     new_board
        bra     generation

quit:   movi8   r0, 0
        sys     EXIT

; step: one generation from [cur] into [nxt]; changed cells are drawn; then they swap.
step:   push    r4, r5, r6, r7
        movi8   r0, 0
        sta     r0, [cells]
        lda     r4, [cur]
        addi    r4, STRIDE + 1  ; the first real cell
        lda     r5, [nxt]
        addi    r5, STRIDE + 1
        movi8   r6, 0           ; row
st_row: movi8   r7, COLS        ; cells left in the row
st_cell:
        ldb     r0, [r4-STRIDE-1]
        ldb     r1, [r4-STRIDE]
        add     r0, r1
        ldb     r1, [r4-STRIDE+1]
        add     r0, r1
        ldb     r1, [r4-1]
        add     r0, r1
        ldb     r1, [r4+1]
        add     r0, r1
        ldb     r1, [r4+STRIDE-1]
        add     r0, r1
        ldb     r1, [r4+STRIDE]
        add     r0, r1
        ldb     r1, [r4+STRIDE+1]
        add     r0, r1
        ldb     r2, [r4]        ; alive now?
        movi8   r1, 1
        cmpq    r0, 3           ; 3 neighbours: alive
        beq     st_new
        cmpq    r0, 2           ; 2: stays as it is
        beq     st_same
        movi8   r1, 0           ; else dead
        bra     st_new
st_same:
        mov     r1, r2
st_new: stb     r1, [r5]
        cmpq    r1, 0
        beq     st_dead
        lda     r0, [cells]
        inc     r0
        sta     r0, [cells]
st_dead:
        cmp     r1, r2
        beq     st_next
        call    draw_cell       ; r1 = new state, r6 = row, r7 = cells left
st_next:
        inc     r4
        inc     r5
        dbnz    r7, st_cell
        addq    r4, 2           ; over the border cells
        addq    r5, 2
        inc     r6
        cmpi8   r6, ROWS
        bcs     st_row
        lda     r0, [cur]       ; swap the boards
        lda     r1, [nxt]
        sta     r1, [cur]
        sta     r0, [nxt]
        pop     r4, r5, r6, r7
        ret

; draw_cell: the cell in row r6 at column COLS - r7, alive if r1 != 0. Keeps r1-r7.
draw_cell:
        push    r1, r2, r3, r4
        movi8   r4, 0
        cmpq    r1, 0
        beq     dc_col
        movi8   r4, CELL_COLOUR
dc_col: movi8   r0, COLS        ; x = (COLS - r7) x 5
        sub     r0, r7
        mov     r1, r0
        shlq    r0, 2
        add     r0, r1
        mov     r1, r6          ; y = Y0 + row x 5
        shlq    r1, 2
        add     r1, r6
        addi    r1, Y0
        movi8   r2, 4
        movi8   r3, 4
        sys     BMP_FILL
        pop     r1, r2, r3, r4
        ret

; seed: a new random board (about one cell in four alive), drawn whole.
seed:   push    r4, r5, r6, r7
        movi8   r0, 0           ; clear the picture below the text row
        movi8   r1, Y0
        movi    r2, 320
        movi8   r3, 240 - Y0
        movi8   r4, 0
        sys     BMP_FILL
        movi    r4, board_a     ; both boards all dead (the border stays dead)
        movi    r5, SIZE * 2
sd_clear:
        movi8   r0, 0
        stb     r0, [r4]
        inc     r4
        dec     r5
        bne     sd_clear
        movi    r0, board_a
        sta     r0, [cur]
        movi    r0, board_b
        sta     r0, [nxt]
        movi8   r0, 0
        sta     r0, [gen]
        sta     r0, [stale]
        sta     r0, [cells]
        movi    r4, board_a + STRIDE + 1
        movi8   r6, 0
sd_row: movi8   r7, COLS
sd_cell:
        sys     RANDOM
        andi    r0, 3
        bne     sd_next         ; 3 in 4: dead
        movi8   r1, 1
        stb     r1, [r4]
        call    draw_cell
        lda     r0, [cells]
        inc     r0
        sta     r0, [cells]
sd_next:
        inc     r4
        dbnz    r7, sd_cell
        addq    r4, 2
        inc     r6
        cmpi8   r6, ROWS
        bcs     sd_row
        pop     r4, r5, r6, r7
        ret

; status: "gen N  cells N" on the text row.
status: movi8   r0, 9
        movi8   r1, 0
        sys     LOCATE
        lda     r0, [gen]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, cells_text
        sys     PRINT
        lda     r0, [cells]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, pad_text
        sys     PRINT
        call    hide
        ret

; hide: no text cursor. COLOR sends the console's text and cursor first; the console sends
; its cursor again only when it moves, so it stays hidden until the next print.
hide:   push    r0, r1, r2
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r0, r1, r2
        ret

cur:         .word 0
nxt:         .word 0
gen:         .word 0
cells:       .word 0
cells_1:     .word 0
cells_2:     .word 0
stale:       .word 0
old_buttons: .word 0
title_text:  .asciz "LIFE gen"
cells_text:  .asciz "  cells "
pad_text:    .asciz "  "
help_text:   .asciz "Space: new"

board_a: .zero  SIZE
board_b: .zero  SIZE
