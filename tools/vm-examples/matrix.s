; MATRIX: green code rain on the text layer. Each of the 40 columns has a drop: a white head
; that writes a new character as it falls, a green trail that fades (bright, green, dark green)
; and is wiped from the top. Now and then the drops spell a word in the middle of the screen.
; Only text cells change (TEXT_PUT, 1 character each): about 120 small messages a frame. The
; knob sets the speed. Type a word and Enter: the rain spells it. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/matrix.s
;   build-sim/hzsim tools/vm-examples/matrix.hzp

        .title  "MATRIX"

COLS       = 40
ROWS       = 30
D_Y        = 0              ; a drop: head row (signed, may be above the top), speed,
D_SPEED    = 2              ; timer, length of its trail
D_T        = 4
D_LEN      = 6
DREC       = 8
C_HEAD     = 0x1001         ; white on black
C_BRIGHT   = 0x100D         ; light green
C_MID      = 0x1003         ; green
C_DARK     = 0x1000 + 16 + 12 ; dark green (cube 0,2,0)
C_WORD     = 0x1005         ; yellow
LAYERS_TEXT = 0x08
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_BACK   = 0x2A
WORD_MAX   = 20

start:  sys     GFX_INIT
        movi8   r0, LAYERS_TEXT
        sys     LAYERS
        movi8   r0, 0           ; all black (opaque)
        movi8   r1, 0
        movi8   r2, COLS
        movi8   r3, ROWS
        push    r4, r5
        movi8   r4, ' '
        movi    r5, C_HEAD
        sys     TEXT_FILL
        pop     r4, r5
        movi8   r0, 0           ; no cursor
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi    r4, drops
        movi8   r5, COLS
init:   call    new_drop
        sys     RANDOM          ; start anywhere above
        andi    r0, 31
        neg     r0
        st      r0, [r4+D_Y]
        addi    r4, DREC
        dbnz    r5, init
        movi    r0, word_hzi
        call    set_word

frame:  call    keys
        sys     KNOB            ; speed: 1-4 steps a frame
        shrq    r0, 6
        inc     r0
        sta     r0, [steps]
st_l:   call    rain
        lda     r0, [steps]
        dec     r0
        sta     r0, [steps]
        bne     st_l
        call    word_tick
        sys     FRAME
        jmp     frame

; rain: every drop whose timer runs out moves down one row.
rain:   push    r4, r5, r6
        movi    r4, drops
        movi8   r6, 0           ; column
rn_l:   ld      r0, [r4+D_T]
        dec     r0
        st      r0, [r4+D_T]
        bgt     rn_next
        ld      r0, [r4+D_SPEED]
        st      r0, [r4+D_T]
        ld      r5, [r4+D_Y]    ; the old head becomes bright trail
        mov     r0, r6
        mov     r1, r5
        movi    r2, C_BRIGHT
        call    recolour
        mov     r1, r5          ; three rows up: green; seven up: dark
        addq    r1, -3
        mov     r0, r6
        movi    r2, C_MID
        call    recolour
        mov     r1, r5
        addq    r1, -7
        mov     r0, r6
        movi    r2, C_DARK
        call    recolour
        mov     r1, r5          ; the end of the trail is wiped
        ld      r0, [r4+D_LEN]
        sub     r1, r0
        mov     r0, r6
        call    wipe
        inc     r5              ; the new head, a new character
        st      r5, [r4+D_Y]
        mov     r0, r6
        mov     r1, r5
        call    head
        ld      r0, [r4+D_LEN]  ; off the bottom with its whole trail: a new drop
        add     r0, r5
        cmpi8   r0, ROWS + 1
        blt     rn_next
        call    new_drop
rn_next:
        addi    r4, DREC
        inc     r6
        cmpi8   r6, COLS
        bcs     rn_l
        pop     r4, r5, r6
        ret

; new_drop: the drop at r4 starts again above the top, with a speed and a length.
new_drop:
        sys     RANDOM
        mov     r1, r0
        andi    r0, 3
        inc     r0
        st      r0, [r4+D_SPEED]
        st      r0, [r4+D_T]
        shrq    r1, 4
        andi    r1, 15
        addi    r1, 9
        st      r1, [r4+D_LEN]
        sys     RANDOM
        andi    r0, 7
        neg     r0
        st      r0, [r4+D_Y]
        ret

; cell: r2 = address of a character for (col r0, row r1) in the shadow map (or 0 if the row
; is off the screen). Keeps r0, r1.
cell:   cmpi8   r1, ROWS        ; unsigned: negative rows too
        bcc     ce_off
        mov     r2, r1
        shlq    r2, 3
        mov     r3, r2
        shlq    r2, 2
        add     r2, r3          ; row x 40
        add     r2, r0
        addi    r2, chars
        ret
ce_off: movi8   r2, 0
        ret

; head: a new random character at (r0, r1), white. A cell of the word keeps its letter.
head:   push    r4
        call    cell
        cmpq    r2, 0
        beq     hd_out
        mov     r4, r2
        call    word_char       ; r3 = the word's letter here, or 0
        cmpq    r3, 0
        bne     hd_put
        push    r0
        sys     RANDOM          ; a character from the table
        andi    r0, 63
        addi    r0, glyphs
        ldb     r3, [r0]
        pop     r0
hd_put: stb     r3, [r4]
        movi    r2, C_HEAD
        call    put
hd_out: pop     r4
        ret

; recolour: the character at (r0, r1) again in colours r2 (a letter of the word: yellow).
recolour:
        push    r2
        call    cell
        mov     r3, r2
        pop     r2
        cmpq    r3, 0
        beq     rc_out
        push    r2
        call    word_char
        pop     r2
        cmpq    r3, 0
        beq     put
        movi    r2, C_WORD
; put: the shadow character at (r0, r1) in colours r2.
put:    push    r4
        push    r0, r1, r2
        call    cell
        mov     r3, r2
        pop     r0, r1, r2
        cmpq    r3, 0
        beq     pt_out
        movi8   r4, 1           ; TEXT_PUT col, row, colours, addr, 1
        sys     TEXT_PUT
pt_out: pop     r4
rc_out: ret

; wipe: the cell (r0, r1) blank, unless it holds a letter of the word.
wipe:   push    r4
        call    cell
        cmpq    r2, 0
        beq     wp_out
        mov     r4, r2
        call    word_char
        cmpq    r3, 0
        bne     wp_out
        movi8   r3, ' '
        stb     r3, [r4]
        movi    r2, C_HEAD
        call    put
wp_out: pop     r4
        ret

; word_char: r3 = the letter of the word shown at (r0, r1), or 0. Keeps r0-r2.
word_char:
        movi8   r3, 0
        push    r2
        lda     r2, [word_on]
        cmpq    r2, 0
        beq     wc_out
        cmpi8   r1, 14          ; the word is on row 14
        bne     wc_out
        lda     r2, [word_x]
        mov     r3, r0
        sub     r3, r2
        lda     r2, [word_n]
        cmp     r3, r2
        bcc     wc_none         ; outside it (unsigned)
        addi    r3, word
        ldb     r3, [r3]
        bra     wc_out
wc_none:
        movi8   r3, 0
wc_out: pop     r2
        ret

; set_word: the word at r0 (zero-terminated) is spelled next.
set_word:
        push    r4
        movi    r1, word
        movi8   r2, 0
sw_l:   ldb     r3, [r0]
        cmpq    r3, 0
        beq     sw_end
        stb     r3, [r1]
        inc     r0
        inc     r1
        inc     r2
        cmpi8   r2, WORD_MAX
        bcs     sw_l
sw_end: sta     r2, [word_n]
        movi8   r0, COLS        ; centred
        sub     r0, r2
        shrq    r0, 1
        sta     r0, [word_x]
        movi8   r0, 0
        sta     r0, [word_on]
        movi    r0, 240         ; it shows after 4 s
        sta     r0, [word_t]
        pop     r4
        ret

; word_tick: the word comes for 8 s, then goes for 12 s.
word_tick:
        lda     r0, [word_t]
        dec     r0
        sta     r0, [word_t]
        bne     wt_out
        lda     r0, [word_on]
        xori    r0, 1
        sta     r0, [word_on]
        movi    r1, 720
        cmpq    r0, 0
        beq     wt_set
        movi    r1, 480
        call    word_show
wt_set: sta     r1, [word_t]
wt_out: ret

; word_show: the word's cells drawn at once (the rain goes round them).
word_show:
        push    r1, r4, r5
        lda     r4, [word_x]
        lda     r5, [word_n]
        cmpq    r5, 0
        beq     ws_out
ws_l:   mov     r0, r4
        movi8   r1, 14
        call    word_char
        push    r3
        call    cell
        pop     r3
        stb     r3, [r2]
        mov     r0, r4
        movi8   r1, 14
        movi    r2, C_WORD
        call    put
        inc     r4
        dbnz    r5, ws_l
ws_out: pop     r1, r4, r5
        ret

; keys: typing collects a word; Enter spells it; Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        bne     ff1_307
        jmp     ky_out
ff1_307:
        cmpi8   r1, KEY_ESCAPE
        bne     ky_ent
        movi8   r0, 0
        sys     EXIT
ky_ent: cmpi8   r1, KEY_ENTER
        bne     ky_bs
        lda     r0, [typed_n]
        cmpq    r0, 0
        beq     keys
        addi    r0, typed
        movi8   r1, 0
        stb     r1, [r0]
        movi    r0, typed
        call    set_word
        movi8   r0, 1           ; show it soon
        sta     r0, [word_t]
        movi8   r0, 0
        sta     r0, [typed_n]
        bra     keys
ky_bs:  cmpi8   r1, KEY_BACK
        bne     ky_ch
        lda     r0, [typed_n]
        cmpq    r0, 0
        beq     keys
        dec     r0
        sta     r0, [typed_n]
        bra     keys
ky_ch:  cmpi8   r0, ' '         ; a printable character
        bcs     keys
        cmpi8   r0, 0x7F
        bcc     keys
        cmpi8   r0, 'a'         ; capitals
        bcs     ky_up
        cmpi8   r0, 'z' + 1
        bcc     ky_up
        addi    r0, -32
ky_up:  lda     r1, [typed_n]
        cmpi8   r1, WORD_MAX
        bcc     keys
        mov     r2, r1
        addi    r2, typed
        stb     r0, [r2]
        inc     r1
        sta     r1, [typed_n]
        jmp     keys
ky_out: ret

steps:      .word 1
word_on:    .word 0
word_t:     .word 0
word_x:     .word 0
word_n:     .word 0
typed_n:    .word 0
word:       .zero WORD_MAX
typed:      .zero WORD_MAX + 1
word_hzi:   .asciz "HZI+  HALTZ"
glyphs:     .ascii "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ<>*+=#$%&@?!/\\|"
            .byte  0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C
drops:      .zero DREC * COLS
chars:      .zero COLS * ROWS
