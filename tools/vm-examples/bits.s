; BITS: how a computer counts. Eight lamps are the eight bits of one byte; each lamp is worth
; twice the one on its right (128 64 32 16 8 4 2 1). The number is shown in decimal, in hex,
; in binary and as the sum of the lit lamps, and the RGB LED shows it as a colour.
;   COUNT  the byte counts up by itself (the knob sets the speed): watch the carries ripple
;   FREE   keys 1-8 switch the lamps, up / down add or take 1, 0 clears
;   QUIZ   make the number asked with the lamps; how many you got right
; Tab (or Enter) changes the mode; keys 1-8 in COUNT go to FREE. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/bits.s
;   build-sim/hzsim tools/vm-examples/bits.hzp

        .title  "BITS"

LAMP_Y     = 56
LAMP_W     = 30
LAMP_X0    = 13             ; lamp i (bit 7 - i) at 13 + 38 i
LAMP_DX    = 38
C_ON       = 5              ; yellow
C_ON_HI    = 1              ; white
C_OFF      = 8              ; dark grey
C_RIM      = 9
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_ENTER  = 0x28
KEY_TAB    = 0x2B
KEY_SPACE  = 0x2C
KEY_UP     = 0x52
KEY_DOWN   = 0x51
M_COUNT    = 0
M_FREE     = 1
M_QUIZ     = 2

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi    r0, 0x0001
        sys     COLOR
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi    r0, 0x0009      ; place values and keys under the lamps
        sys     COLOR
        movi8   r4, 0
pv_l:   mov     r0, r4          ; column of lamp i's middle: (13 + 38 i + 15) / 8 - 1
        movi8   r1, LAMP_DX
        mul     r0, r1
        addi    r0, LAMP_X0 + 15 - 8
        shrq    r0, 3
        movi8   r1, 12
        sys     LOCATE
        movi8   r0, 128
        shr     r0, r4
        movi8   r1, 0
        sys     PRINT_NUM
        inc     r4
        cmpq    r4, 7
        bls     pv_l
        movi    r0, 0x0008
        sys     COLOR
        movi8   r4, 0
ky_l:   mov     r0, r4
        movi8   r1, LAMP_DX
        mul     r0, r1
        addi    r0, LAMP_X0 + 15
        shrq    r0, 3
        movi8   r1, 13
        sys     LOCATE
        mov     r0, r4
        addi    r0, '1'
        sys     PUTC
        inc     r4
        cmpq    r4, 7
        bls     ky_l
        movi8   r0, 0           ; every lamp off, drawn
        sta     r0, [value]
        movi    r0, 0x1FF       ; not a byte: all lamps differ
        sta     r0, [shown]
        movi8   r0, M_COUNT
        sta     r0, [mode]
        call    mode_text
        sys     TIME_MS
        sta     r0, [tick]

frame:  call    keys
        lda     r0, [mode]
        cmpq    r0, M_COUNT
        bne     fr_show
        sys     KNOB            ; every 40 + (255 - knob) x 4 ms: one more
        neg     r0
        addi    r0, 255
        shlq    r0, 2
        addi    r0, 40
        mov     r2, r0
        sys     TIME_MS
        lda     r1, [tick]
        sub     r0, r1
        cmp     r0, r2
        bcs     fr_show
        sys     TIME_MS
        sta     r0, [tick]
        lda     r0, [value]
        inc     r0
        andi    r0, 255
        sta     r0, [value]
fr_show:
        call    show
        sys     FRAME
        jmp     frame

; show: lamps that changed, the numbers, the sum, the LED, a tick.
show:   push    r4, r5
        lda     r0, [value]
        lda     r1, [shown]
        cmp     r0, r1
        bne     sh_go
        pop     r4, r5
        ret
sh_go:  xor     r1, r0          ; bits that changed
        mov     r5, r1
        sta     r0, [shown]
        movi8   r4, 0
sh_lamp:
        movi8   r0, 128
        shr     r0, r4
        and     r0, r5
        beq     sh_nx
        mov     r0, r4
        call    lamp
sh_nx:  inc     r4
        cmpq    r4, 7
        bls     sh_lamp
        call    numbers
        call    led
        lda     r1, [value]     ; a short tick, higher for bigger numbers
        shlq    r1, 2
        addi    r1, 200
        movi8   r0, 0
        movi8   r2, 25
        sys     TONE
        call    quiz_check
        pop     r4, r5
        ret

; lamp: lamp r0 (0 = bit 7) drawn on or off.
lamp:   push    r4, r5, r6
        mov     r5, r0
        movi8   r1, LAMP_DX
        mul     r0, r1
        addi    r0, LAMP_X0
        mov     r6, r0          ; x
        movi8   r0, 128
        shr     r0, r5
        lda     r1, [value]
        and     r0, r1
        movi8   r4, C_OFF
        beq     la_c
        movi8   r4, C_ON
la_c:   push    r4
        mov     r0, r6          ; the rim
        movi8   r1, LAMP_Y
        movi8   r2, LAMP_W
        movi8   r3, LAMP_W
        movi8   r4, C_RIM
        sys     BMP_FILL
        pop     r4
        mov     r0, r6          ; the glass, with its corners cut
        addq    r0, 2
        movi8   r1, LAMP_Y + 2
        movi8   r2, LAMP_W - 4
        movi8   r3, LAMP_W - 4
        sys     BMP_FILL
        movi8   r4, 0
        mov     r0, r6
        movi8   r1, LAMP_Y
        movi8   r2, 2
        movi8   r3, 2
        sys     BMP_FILL
        mov     r0, r6
        addi    r0, LAMP_W - 2
        movi8   r1, LAMP_Y
        sys     BMP_FILL
        mov     r0, r6
        movi8   r1, LAMP_Y + LAMP_W - 2
        sys     BMP_FILL
        mov     r0, r6
        addi    r0, LAMP_W - 2
        movi8   r1, LAMP_Y + LAMP_W - 2
        sys     BMP_FILL
        movi8   r0, 128         ; on: a bright spot
        shr     r0, r5
        lda     r1, [value]
        and     r0, r1
        beq     la_out
        mov     r0, r6
        addq    r0, 6
        movi8   r1, LAMP_Y + 6
        movi8   r2, 6
        movi8   r3, 6
        movi8   r4, C_ON_HI
        sys     BMP_FILL
la_out: pop     r4, r5, r6
        ret

; numbers: decimal, hex, binary, the sum of the lit lamps.
numbers:
        push    r4, r5
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 4
        movi8   r1, 16
        sys     LOCATE
        movi    r0, t_dec
        sys     PRINT
        movi    r0, 0x0005
        sys     COLOR
        lda     r0, [value]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 4
        movi8   r1, 18
        sys     LOCATE
        movi    r0, t_hex
        sys     PRINT
        movi    r0, 0x0006
        sys     COLOR
        lda     r0, [value]     ; two hex digits
        shrq    r0, 4
        addi    r0, hexd
        ldb     r0, [r0]
        sys     PUTC
        lda     r0, [value]
        andi    r0, 15
        addi    r0, hexd
        ldb     r0, [r0]
        sys     PUTC
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 4
        movi8   r1, 20
        sys     LOCATE
        movi    r0, t_bin
        sys     PRINT
        movi    r0, 0x000D
        sys     COLOR
        movi8   r4, 0
nb_b:   movi8   r0, 128
        shr     r0, r4
        lda     r1, [value]
        and     r0, r1
        movi8   r0, '0'
        beq     nb_bp
        movi8   r0, '1'
nb_bp:  sys     PUTC
        inc     r4
        cmpq    r4, 7
        bls     nb_b
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 4
        movi8   r1, 22
        sys     LOCATE
        movi    r0, t_sum
        sys     PRINT
        movi    r0, 0x0005
        sys     COLOR
        movi8   r5, 0           ; anything printed yet?
        movi8   r4, 0
nb_s:   movi8   r0, 128
        shr     r0, r4
        lda     r1, [value]
        and     r1, r0
        beq     nb_sn
        cmpq    r5, 0
        beq     nb_first
        push    r0
        movi8   r0, '+'
        sys     PUTC
        pop     r0
nb_first:
        movi8   r5, 1
        movi8   r1, 0
        sys     PRINT_NUM
nb_sn:  inc     r4
        cmpq    r4, 7
        bls     nb_s
        cmpq    r5, 0
        bne     nb_eq
        movi8   r0, '0'
        sys     PUTC
nb_eq:  movi    r0, t_eq
        sys     PRINT
        lda     r0, [value]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
        movi    r0, t_pad
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        pop     r4, r5
        ret

; led: the RGB LED: red from bits 7-5, green 4-2, blue 1-0.
led:    push    r4, r5
        lda     r3, [value]
        mov     r1, r3
        andi    r1, 0xE0
        mov     r2, r3
        andi    r2, 0x1C
        shlq    r2, 3
        andi    r3, 3
        shlq    r3, 6
        movi8   r0, 0           ; SOLID
        movi8   r4, 0
        movi8   r5, 0
        sys     LED
        pop     r4, r5
        ret

; keys: digits, arrows, Tab / Enter, Esc.
keys:   sys     KEY_GET
        cmpq    r1, 0
        bne     k_go
        ret
k_go:   cmpi8   r1, KEY_ESCAPE
        bne     k_mode
        movi8   r0, 0
        sys     EXIT
k_mode: cmpi8   r1, KEY_TAB
        beq     k_next
        cmpi8   r1, KEY_ENTER
        bne     k_dig
k_next: lda     r0, [mode]
        inc     r0
        cmpq    r0, M_QUIZ
        bls     k_m
        movi8   r0, M_COUNT
k_m:    sta     r0, [mode]
        call    mode_set
        bra     keys
k_dig:  cmpi8   r0, '1'         ; 1-8: a lamp
        bcs     k_zero
        cmpi8   r0, '8' + 1
        bcc     k_zero
        addi    r0, -'1'
        movi8   r1, 128
        shr     r1, r0
        lda     r0, [value]
        xor     r0, r1
        sta     r0, [value]
        call    to_free
        bra     keys
k_zero: cmpi8   r0, '0'
        bne     k_up
        movi8   r0, 0
        sta     r0, [value]
        call    to_free
        bra     keys
k_up:   movi8   r2, 1
        cmpi8   r1, KEY_UP
        beq     k_add
        cmpi8   r1, KEY_SPACE
        beq     k_add
        movi    r2, -1
        cmpi8   r1, KEY_DOWN
        bne     keys
k_add:  lda     r0, [value]
        add     r0, r2
        andi    r0, 255
        sta     r0, [value]
        call    to_free
        jmp     keys

; to_free: a key that changes the lamps ends COUNT.
to_free:
        lda     r0, [mode]
        cmpq    r0, M_COUNT
        bne     tf_out
        movi8   r0, M_FREE
        sta     r0, [mode]
        call    mode_set
tf_out: ret

; mode_set: a new mode: QUIZ asks a number and starts with the lamps off.
mode_set:
        lda     r0, [mode]
        cmpq    r0, M_QUIZ
        bne     mode_text
        movi8   r0, 0
        sta     r0, [value]
        sta     r0, [right]
        call    new_target
; mode_text: the mode line (row 26) and the quiz line (row 8).
mode_text:
        movi    r0, 0x1003
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 26
        sys     LOCATE
        lda     r0, [mode]
        movi8   r1, 38
        mul     r0, r1
        addi    r0, t_modes
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 28
        sys     LOCATE
        movi    r0, t_help
        sys     PRINT
        jmp     quiz_text

; new_target: a number to make, 1-255, not the one now.
new_target:
        sys     RANDOM
        andi    r0, 255
        beq     new_target
        lda     r1, [value]
        cmp     r0, r1
        beq     new_target
        sta     r0, [target]
        ret

; quiz_text: "Make 77 with the lamps!  right: 3" in QUIZ, else blank.
quiz_text:
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 4
        sys     LOCATE
        lda     r0, [mode]
        cmpq    r0, M_QUIZ
        beq     qt_go
        movi    r0, t_blank
        sys     PRINT
        bra     qt_out
qt_go:  movi    r0, 0x000C
        sys     COLOR
        movi    r0, t_make
        sys     PRINT
        lda     r0, [target]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_with
        sys     PRINT
        lda     r0, [right]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_pad
        sys     PRINT
qt_out: movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        ret

; quiz_check: in QUIZ, the number made: a cheer and the next.
quiz_check:
        lda     r0, [mode]
        cmpq    r0, M_QUIZ
        bne     qc_out
        lda     r0, [value]
        lda     r1, [target]
        cmp     r0, r1
        bne     qc_out
        lda     r0, [right]
        inc     r0
        sta     r0, [right]
        push    r4
        movi8   r0, 1           ; voice B: a little fanfare
        movi8   r1, 1
        movi8   r2, 90
        movi    r3, fanfare
        movi8   r4, 4
        sys     NOTES
        pop     r4
        call    new_target
        call    quiz_text
qc_out: ret

value:      .word 0
shown:      .word 0
mode:       .word 0
tick:       .word 0
target:     .word 0
right:      .word 0
hexd:       .ascii "0123456789ABCDEF"
fanfare:    .byte 72, 1, 76, 1, 79, 1, 84, 3
t_title:    .asciz "BITS: how a computer counts"
t_dec:      .asciz "decimal "
t_hex:      .asciz "hex     "
t_bin:      .asciz "binary  "
t_sum:      .asciz "lamps   "
t_eq:       .asciz " = "
t_pad:      .asciz "   "
t_blank:    .asciz "                                      "
t_make:     .asciz "Make "
t_with:     .asciz " with the lamps!   right: "
t_help:     .asciz "Tab: mode  1-8: lamps  Up/Down: +1 -1"
t_modes:    .asciz "COUNT: it counts by itself (knob)    "
            .asciz "FREE: switch the lamps yourself      "
            .asciz "QUIZ: make the number with the lamps "
