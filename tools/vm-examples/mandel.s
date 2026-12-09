; MANDEL: the Mandelbrot set, worked out point by point on the bitmap layer, a row at a time.
; The numbers are fixed point 4.12 (4096 = 1.0). The VM's MUL keeps only 16 bits, so the
; program first fills a table of squares (16385 words, n * n / 4096 for n = 0 .. 4.0, made
; with additions only: (n + 1)^2 = n^2 + 2n + 1), and then needs no multiply at all:
;   x' = x^2 - y^2 + cx      y' = (x + y)^2 - x^2 - y^2 + cy      (= 2xy + cy)
; about 33 instructions a step. Four views, the whole set first; a picture is some ten to
; fifty million instructions, so the CPU knob shows plainly how fast the CPU is.
; Space (or 3 s after a picture is done): the next view. Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/mandel.s
;   build-sim/hzsim tools/vm-examples/mandel.hzp

        .title  "MANDEL"

W          = 320
H          = 240
PAL        = 32             ; colours 32..63: the escape time; inside the set: 16 (black)
INSIDE     = 16
LAYERS_BMP_TEXT = 0x09
TWO        = 8192           ; 2.0 in 4.12
FOUR       = 16384          ; 4.0
SQ         = 0x7000         ; the table of squares: 16385 words, up to 0xF002
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C
VIEWS      = 4
; a view: x of the left edge, y of the top edge, step per pixel (all 4.12), iterations
V_X = 0
V_Y = 2
V_STEP = 4
V_ITER = 6

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r0, PAL
        movi    r1, colours
        movi8   r2, 32
        sys     PALETTE
        call    make_squares
        movi8   r0, 0
        sta     r0, [view]

picture:
        movi8   r0, 0           ; clear
        movi8   r1, 0
        movi    r2, W
        movi8   r3, H
        push    r4
        movi8   r4, 0
        sys     BMP_FILL
        pop     r4
        call    caption
        lda     r4, [view]      ; the view's record
        shlq    r4, 3
        addi    r4, views
        ld      r0, [r4+V_X]
        sta     r0, [left]
        ld      r0, [r4+V_STEP]
        sta     r0, [step]
        ld      r0, [r4+V_ITER]
        sta     r0, [iters]
        ld      r0, [r4+V_Y]
        sta     r0, [cy]
        movi8   r0, 0
        sta     r0, [row]
        sys     TIME_MS
        sta     r0, [t_start]
        sta     r1, [t_start+2]

next_row:
        lda     r0, [left]
        sta     r0, [cx]
        movi8   r0, 0
        sta     r0, [col]
next_col:
        lda     r7, [iters]     ; steps left
        lda     r5, [cx]
        lda     r6, [cy]
        mov     r0, r6          ; r1 = cy^2 (|cy| > 2: outside, no test)
        cmpq    r0, 0
        bge     t_y
        neg     r0
t_y:    cmpi    r0, TWO
        bhi     start_z
        shlq    r0, 1
        addi    r0, SQ
        ld      r1, [r0]
        ; in the main cardioid when q (q + x') <= cy^2 / 4, x' = cx - 1/4, q = x'^2 + cy^2.
        ; Only where q <= 1 (the cardioid is all there); the product from the squares:
        ; 4ab = (a + b)^2 - (a - b)^2 with a = q, b = q + x'.
        mov     r2, r5
        addi    r2, -1024       ; r2 = x'
        mov     r0, r2
        cmpq    r0, 0
        bge     t_x
        neg     r0
t_x:    cmpi    r0, FOUR
        bhi     bulb
        shlq    r0, 1
        addi    r0, SQ
        ld      r3, [r0]        ; r3 = x'^2 (kept for a - b = -x')
        mov     r0, r3
        add     r0, r1          ; q
        cmpi    r0, 4096
        bhi     bulb
        shlq    r0, 1           ; 2q + x' = a + b, within -1 .. 3
        add     r0, r2
        bpl     t_ab
        neg     r0
t_ab:   shlq    r0, 1
        addi    r0, SQ
        ld      r0, [r0]
        sub     r0, r3          ; 4ab (signed: below 8.0 in these views)
        sarq    r0, 2
        mov     r2, r1
        shrq    r2, 2           ; cy^2 / 4, less 2 for the squares' rounding (near the
        addq    r2, -2          ; cusp both sides are tiny; there it iterates instead)
        cmp     r0, r2
        bgt     bulb
        jmp     inside
bulb:   mov     r0, r5          ; in the bulb left of it: (cx + 1)^2 + cy^2 <= 1/16
        addi    r0, 4096
        cmpq    r0, 0
        bge     t_b
        neg     r0
t_b:    cmpi    r0, 1024
        bhi     start_z
        shlq    r0, 1
        addi    r0, SQ
        ld      r0, [r0]
        add     r0, r1
        cmpi    r0, 254         ; 1/16, less 2 for the rounding
        bhi     start_z
        jmp     inside
start_z:
        movi8   r2, 0           ; z = x + iy = 0
        movi8   r3, 0
iterate:
        mov     r0, r2          ; |x| > 2 or |y| > 2: gone
        cmpq    r0, 0
        bge     ax
        neg     r0
ax:     cmpi    r0, TWO
        bhi     escaped
        mov     r1, r3
        cmpq    r1, 0
        bge     ay
        neg     r1
ay:     cmpi    r1, TWO
        bhi     escaped
        shlq    r0, 1           ; r0 = x^2
        addi    r0, SQ
        ld      r0, [r0]
        shlq    r1, 1           ; r1 = y^2
        addi    r1, SQ
        ld      r1, [r1]
        mov     r4, r0          ; x^2 + y^2 > 4: gone (unsigned: at most 8.0)
        add     r4, r1
        cmpi    r4, FOUR
        bhi     escaped
        mov     r4, r2          ; r4 = (x + y)^2, |x + y| <= 4
        add     r4, r3
        bpl     sum_pos
        neg     r4
sum_pos:
        shlq    r4, 1
        addi    r4, SQ
        ld      r4, [r4]
        sub     r4, r0          ; - x^2 - y^2 = 2xy (exact modulo 65536, and it fits)
        sub     r4, r1
        add     r4, r6          ; y = 2xy + cy
        mov     r3, r4
        sub     r0, r1          ; x = x^2 - y^2 + cx
        add     r0, r5
        mov     r2, r0
        dbnz    r7, iterate
inside: movi8   r0, INSIDE
        bra     plot
escaped:
        lda     r0, [iters]     ; the colour from the steps it took
        sub     r0, r7
        andi    r0, 31
        addi    r0, PAL
plot:   lda     r1, [col]
        mov     r2, r1
        addi    r2, line
        stb     r0, [r2]
        inc     r1
        sta     r1, [col]
        lda     r0, [cx]
        lda     r2, [step]
        add     r0, r2
        sta     r0, [cx]
        cmpi    r1, W
        bcc     row_done
        jmp     next_col
row_done:

        movi8   r0, 0           ; the row is done: send it
        lda     r1, [row]
        movi    r2, line
        movi    r3, W
        sys     BMP_PIXELS
        lda     r1, [row]
        mov     r0, r1
        andi    r0, 1
        beq     no_frame        ; a frame every second row
        call    frame
no_frame:
        lda     r0, [cy]
        lda     r2, [step]
        sub     r0, r2
        sta     r0, [cy]
        lda     r1, [row]
        inc     r1
        sta     r1, [row]
        cmpi8   r1, H
        bcc     pic_done
        jmp     next_row
pic_done:

        call    done_line       ; the time it took, then wait
        movi8   r0, 3           ; ok sound
        movi8   r1, 1
        sys     SFX
        movi8   r5, 180         ; 3 s, or Space
look:   call    frame
        dbnz    r5, look
next_view:
        lda     r0, [view]
        inc     r0
        cmpq    r0, VIEWS
        bcs     view_ok
        movi8   r0, 0
view_ok:
        sta     r0, [view]
        jmp     picture

; frame: FRAME and the keys. Space jumps to the next view (sp put back first).
frame:  push    r0, r1, r2
        sys     FRAME
f_key:  sys     KEY_GET
        cmpq    r1, 0
        beq     f_out
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        cmpi8   r1, KEY_SPACE
        bne     f_key
        movi    r0, 0xFFFE      ; nothing else on the stack matters: start it afresh
        setsp   r0
        jmp     next_view
f_out:  pop     r0, r1, r2
        ret

quit:   movi8   r0, 0
        sys     EXIT

; make_squares: SQ[n] = n * n / 4096 for n = 0 .. 16384, from (n + 1)^2 = n^2 + 2n + 1 kept
; in 32 bits (r3:r2). SQ[16384] = 65536 wraps to 0, which is right modulo 65536.
make_squares:
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        movi    r0, making_text
        sys     PRINT
        call    hide
        sys     FRAME
        movi    r4, SQ          ; where the next square goes
        movi8   r2, 0           ; n^2, low word
        movi8   r3, 0           ; n^2, high word
        movi8   r5, 0           ; n
        movi    r7, 16385
        movi8   r6, 0
ms_loop:
        mov     r0, r2          ; (high:low) >> 12
        shrq    r0, 12
        mov     r1, r3
        shlq    r1, 4
        or      r0, r1
        st      r0, [r4]
        addq    r4, 2
        mov     r0, r5          ; n^2 += 2n + 1
        shlq    r0, 1
        inc     r0
        add     r2, r0
        adc     r3, r6
        inc     r5
        dbnz    r7, ms_loop
        ret

; caption: the view's name on the bottom row.
caption:
        movi    r0, 0x0001      ; CLS fills with the colours set: transparent, not black
        sys     COLOR
        sys     CLS
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        movi    r0, 0x1005      ; yellow on opaque black, over the picture
        sys     COLOR
        movi    r0, name_text
        sys     PRINT
        lda     r0, [view]
        shlq    r0, 1
        addi    r0, view_names
        ld      r0, [r0]
        sys     PRINT
        call    hide
        ret

; done_line: "  12.3 s" after the name.
done_line:
        movi    r0, 0x1009
        sys     COLOR
        movi    r0, took_text
        sys     PRINT
        sys     TIME_MS
        lda     r2, [t_start]
        lda     r3, [t_start+2]
        sub     r0, r2          ; 32-bit difference, ms
        sbc     r1, r3
        movi    r2, 100         ; tenths of a second (up to 6553 s)
        cmpq    r1, 0
        bne     dl_long
        divu    r0, r2
        push    r0
        movi8   r1, 10
        divu    r0, r1
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, '.'
        sys     PUTC
        pop     r0
        movi8   r1, 10
        modu    r0, r1
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, sec_text
        sys     PRINT
        call    hide
        ret
dl_long:
        movi    r0, long_text
        sys     PRINT
        ret

; hide: no text cursor. COLOR sends the console's text and cursor first; the console sends
; its cursor again only when it moves, so it stays hidden until the next print.
hide:   push    r0, r1, r2
        movi    r0, 0x1009
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r0, r1, r2
        ret

view:       .word 0
row:        .word 0
col:        .word 0
cx:         .word 0
cy:         .word 0
left:       .word 0
step:       .word 0
iters:      .word 0
t_start:    .word 0, 0
; x left, y top, step (4.12), iterations
views:      .word -10240, 5400, 45, 32        ; the whole set: x -2.5 .. 1.0
            .word -3212, 571, 1, 64           ; seahorse valley, around -0.745 + 0.11i
            .word -7402, 120, 1, 64           ; a small copy of the set on the antenna, -1.76
            .word -975, 4479, 2, 64           ; the tip of a thread, around -0.16 + 1.035i
view_names: .word v0, v1, v2, v3
v0:         .asciz "THE WHOLE SET"
v1:         .asciz "SEAHORSE VALLEY"
v2:         .asciz "A SMALL COPY"
v3:         .asciz "A THREAD"
name_text:  .asciz " MANDELBROT  "
took_text:  .asciz "  "
sec_text:   .asciz " s"
long_text:  .asciz "> 65 s"
making_text: .asciz " MANDEL: a table of squares first..."

; 32 escape colours (RGB565): blues, oranges, greens
colours:
        .word   0x112B, 0x190E, 0x20F1, 0x3913, 0x6136, 0x8159, 0xB17C, 0xE9BF
        .word   0x588A, 0x70CB, 0x88EB, 0x990B, 0xB129, 0xC947, 0xE1E6, 0xFB26
        .word   0x5982, 0x7263, 0x8B63, 0x9CA4, 0xADA4, 0xA665, 0x9726, 0x87E6
        .word   0x22C2, 0x1B83, 0x1C45, 0x2508, 0x25AC, 0x2E71, 0x3737, 0x37FE

line:   .zero   W
