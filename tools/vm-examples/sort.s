; SORT: four sorting methods, one after the other, on 64 coloured bars (the bitmap layer).
; Every compare moves the white marks under the two bars being compared; every swap flashes
; both bars white and beeps at the height of the bar. The counters show the work each
; method does. Shows the CPU module best: turn the CPU knob down and follow one compare at a
; time; at full speed the program's own pace is set by the knob on the I/O module (1 to 32
; steps a frame). Space: the next method, Esc: quit.
; Quicksort is recursive (the stack, push and pop); Space leaves it from any depth by putting
; sp back (getsp / setsp).
;   python3 tools/hzasm.py tools/vm-examples/sort.s
;   build-sim/hzsim tools/vm-examples/sort.hzp

        .title  "SORT"

N          = 64             ; bars, values 1..64
BOTTOM     = 232            ; the bars stand on this line
BAR_TOP    = 40             ; the highest bar (64 x 3 pixels) starts here
MARK_Y     = 234            ; compare marks under the bars
PAL        = 64             ; bar colours: palette 64..127, value v = colour 63 + v
LAYERS_BMP_TEXT = 0x09
WHITE      = 1
GREEN      = 3
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C
METHODS    = 4

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi8   r0, PAL
        movi    r1, rainbow
        movi8   r2, 64
        sys     PALETTE
        movi8   r0, 0
        sta     r0, [method]

round:  getsp   r0              ; Space comes back here from any depth
        sta     r0, [round_sp]
        call    shuffle
        call    heading
        call    draw_all
        movi8   r0, 45          ; show the mess for 3/4 s
        call    wait
        lda     r0, [method]
        shlq    r0, 1
        addi    r0, sorters
        ld      r0, [r0]
        callr   r0
        call    unmark
        call    finale
        movi8   r0, 90
        call    wait
next_method:
        lda     r0, [method]
        inc     r0
        cmpq    r0, METHODS
        bcs     method_ok
        movi8   r0, 0
method_ok:
        sta     r0, [method]
        jmp     round

; ---- the four methods: each sorts arr[0..N-1] with greater and swap ----

bubble: movi8   r4, N - 1       ; the last place still unsorted
b_pass: movi8   r5, 0           ; i
        movi8   r6, 0           ; swapped in this pass?
b_step: cmp     r5, r4
        bcc     b_end_pass
        mov     r0, r5
        mov     r1, r5
        inc     r1
        call    greater         ; arr[i] > arr[i + 1]?
        cmpq    r0, 0
        beq     b_next
        mov     r0, r5
        mov     r1, r5
        inc     r1
        call    swap
        movi8   r6, 1
b_next: inc     r5
        bra     b_step
b_end_pass:
        cmpq    r6, 0
        beq     b_done          ; no swap: sorted
        dec     r4
        bne     b_pass
b_done: ret

insertion:
        movi8   r4, 1           ; arr[0..r4-1] is sorted
i_next: cmpi8   r4, N
        bcc     i_done
        mov     r5, r4          ; move arr[r4] down to its place
i_down: cmpq    r5, 0
        beq     i_placed
        mov     r0, r5
        dec     r0
        mov     r1, r5
        call    greater         ; arr[j - 1] > arr[j]?
        cmpq    r0, 0
        beq     i_placed
        mov     r0, r5
        dec     r0
        mov     r1, r5
        call    swap
        dec     r5
        bra     i_down
i_placed:
        inc     r4
        bra     i_next
i_done: ret

selection:
        movi8   r4, 0           ; the place to fill
s_next: cmpi8   r4, N - 1
        bcc     s_done
        mov     r6, r4          ; the smallest so far
        mov     r5, r4
        inc     r5
s_scan: cmpi8   r5, N
        bcc     s_found
        mov     r0, r6
        mov     r1, r5
        call    greater         ; arr[min] > arr[j]?
        cmpq    r0, 0
        beq     s_more
        mov     r6, r5
s_more: inc     r5
        bra     s_scan
s_found:
        cmp     r6, r4
        beq     s_placed
        mov     r0, r4
        mov     r1, r6
        call    swap
s_placed:
        inc     r4
        bra     s_next
s_done: ret

quick:  movi8   r0, 0
        movi8   r1, N - 1
; qs: sorts arr[r0..r1] (signed indexes; r1 may be r0 - 1). Lomuto partition, pivot = arr[hi].
qs:     cmp     r0, r1
        bge     qs_ret
        push    r4, r5, r6, r7
        mov     r4, r0          ; lo
        mov     r5, r1          ; hi, the pivot's place
        mov     r6, r0          ; where the next smaller value goes
        mov     r7, r0          ; j
qs_scan:
        cmp     r7, r5
        bge     qs_split
        mov     r0, r5
        mov     r1, r7
        call    greater         ; pivot > arr[j]?
        cmpq    r0, 0
        beq     qs_skip
        cmp     r6, r7
        beq     qs_same
        mov     r0, r6
        mov     r1, r7
        call    swap
qs_same:
        inc     r6
qs_skip:
        inc     r7
        bra     qs_scan
qs_split:
        cmp     r6, r5
        beq     qs_halves
        mov     r0, r6
        mov     r1, r5
        call    swap
qs_halves:
        mov     r0, r4          ; left of the pivot
        mov     r1, r6
        dec     r1
        call    qs
        mov     r0, r6          ; right of the pivot
        inc     r0
        mov     r1, r5
        call    qs
        pop     r4, r5, r6, r7
qs_ret: ret

; ---- steps ----

; greater: r0 = 1 if arr[r0] > arr[r1], else 0. Counts a compare, moves the marks, one step.
greater:
        push    r2, r3
        push    r0, r1
        call    mark
        lda     r2, [compares]
        inc     r2
        sta     r2, [compares]
        pop     r0, r1
        addi    r0, arr
        ldb     r2, [r0]
        addi    r1, arr
        ldb     r3, [r1]
        movi8   r0, 0
        cmp     r3, r2          ; arr[j] < arr[i]?
        bcc     g_no
        movi8   r0, 1
g_no:   push    r0
        call    step
        pop     r0
        pop     r2, r3
        ret

; swap: exchanges arr[r0] and arr[r1], flashes both bars white, beeps, one step; the bars get
; their own colours back with the next frame.
swap:   push    r4, r5
        mov     r4, r0
        mov     r5, r1
        addi    r0, arr
        addi    r1, arr
        ldb     r2, [r0]
        ldb     r3, [r1]
        stb     r3, [r0]
        stb     r2, [r1]
        lda     r0, [swaps]
        inc     r0
        sta     r0, [swaps]
        mov     r1, r2          ; beep: 200 Hz + 20 Hz for each step of the value moved
        movi8   r0, 20
        mul     r1, r0
        addi    r1, 200
        movi8   r0, 0           ; voice A
        movi8   r2, 25          ; ms
        sys     TONE
        mov     r0, r4
        movi8   r1, WHITE
        call    bar
        mov     r0, r5
        movi8   r1, WHITE
        call    bar
        call    step
        mov     r0, r4
        movi8   r1, 0
        call    bar
        mov     r0, r5
        movi8   r1, 0
        call    bar
        pop     r4, r5
        ret

; step: one step done. Every (knob / 8 + 1) steps: a frame.
step:   push    r0, r1
        lda     r1, [pending]
        inc     r1
        sta     r1, [pending]
        sys     KNOB            ; 0..255
        shrq    r0, 3
        inc     r0              ; 1..32 steps a frame
        cmp     r1, r0
        bcs     step_out
        movi8   r0, 0
        sta     r0, [pending]
        call    frame
step_out:
        pop     r0, r1
        ret

; frame: the counters, then FRAME, then the keys.
frame:  push    r0, r1, r2
        movi8   r0, 10
        movi8   r1, 2
        sys     LOCATE
        lda     r0, [compares]
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, 27
        movi8   r1, 2
        sys     LOCATE
        lda     r0, [swaps]
        movi8   r1, 0
        sys     PRINT_NUM
        call    hide
        sys     FRAME
f_key:  sys     KEY_GET         ; r1 = usage, 0 = none
        cmpq    r1, 0
        beq     f_out
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        cmpi8   r1, KEY_SPACE
        bne     f_key
        lda     r0, [round_sp]  ; the next method, from any depth
        setsp   r0
        call    unmark
        jmp     next_method
f_out:  pop     r0, r1, r2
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

quit:   movi8   r0, 0
        sys     EXIT

; wait: r0 frames.
wait:   push    r4
        mov     r4, r0
w_loop: call    frame
        dbnz    r4, w_loop
        pop     r4
        ret

; ---- drawing ----

; bar: draws bar r0 in colour r1 (0: its own colour).
bar:    push    r4, r5
        mov     r5, r0
        push    r1
        mov     r0, r5          ; x = index x 5
        shlq    r0, 2
        add     r0, r5
        push    r0
        movi8   r1, BAR_TOP     ; clear the column
        movi8   r2, 4
        movi8   r3, BOTTOM - BAR_TOP
        movi8   r4, 0
        sys     BMP_FILL
        pop     r0
        pop     r4              ; the colour
        movi    r1, arr
        add     r1, r5
        ldb     r3, [r1]        ; the value
        cmpq    r4, 0
        bne     bar_c
        mov     r4, r3
        addi    r4, PAL - 1
bar_c:  mov     r2, r3          ; height = 3 x value
        shlq    r3, 1
        add     r3, r2
        movi8   r1, BOTTOM
        sub     r1, r3
        movi8   r2, 4
        sys     BMP_FILL
        pop     r4, r5
        ret

draw_all:
        push    r4
        movi8   r0, 0           ; clear the bar area and the marks
        movi8   r1, BAR_TOP
        movi    r2, 320
        movi8   r3, 240 - BAR_TOP
        movi8   r4, 0
        sys     BMP_FILL
        movi8   r4, 0
da_loop:
        mov     r0, r4
        movi8   r1, 0
        call    bar
        inc     r4
        cmpi8   r4, N
        bcs     da_loop
        pop     r4
        ret

; mark: white marks under bars r0 and r1 (the old ones go).
mark:   push    r4, r5
        mov     r4, r0
        mov     r5, r1
        call    unmark
        sta     r4, [mark_a]
        sta     r5, [mark_b]
        mov     r0, r4
        movi8   r1, WHITE
        call    mark1
        mov     r0, r5
        movi8   r1, WHITE
        call    mark1
        pop     r4, r5
        ret

unmark: lda     r0, [mark_a]
        movi8   r1, 0
        call    mark1
        lda     r0, [mark_b]
        movi8   r1, 0
        call    mark1
        ret

; mark1: a 4 x 4 square under bar r0 in colour r1.
mark1:  push    r4
        mov     r4, r1
        mov     r1, r0
        shlq    r0, 2
        add     r0, r1
        movi8   r1, MARK_Y
        movi8   r2, 4
        movi8   r3, 4
        sys     BMP_FILL
        pop     r4
        ret

; finale: the sorted bars turn green from left to right with a rising scale.
finale: push    r4
        movi8   r4, 0
fin_up: mov     r0, r4
        movi8   r1, GREEN
        call    bar
        movi    r1, arr
        add     r1, r4
        ldb     r1, [r1]
        movi8   r0, 20
        mul     r1, r0
        addi    r1, 200
        movi8   r0, 0
        movi8   r2, 15
        sys     TONE
        call    frame
        inc     r4
        cmpi8   r4, N
        bcs     fin_up
        movi8   r0, 3           ; ok sound on voice B
        movi8   r1, 1
        sys     SFX
        pop     r4
        ret

; shuffle: arr = 1..N in a random order (Fisher-Yates); counters to 0.
shuffle:
        push    r4, r5
        movi8   r4, 0
sh_fill:
        mov     r0, r4
        inc     r0
        movi    r1, arr
        add     r1, r4
        stb     r0, [r1]
        inc     r4
        cmpi8   r4, N
        bcs     sh_fill
        movi8   r4, N - 1
sh_mix: sys     RANDOM
        mov     r1, r4
        inc     r1
        modu    r0, r1          ; j = 0..i
        addi    r0, arr
        movi    r1, arr
        add     r1, r4
        ldb     r2, [r0]
        ldb     r3, [r1]
        stb     r3, [r0]
        stb     r2, [r1]
        dec     r4
        bne     sh_mix
        movi8   r0, 0
        sta     r0, [compares]
        sta     r0, [swaps]
        sta     r0, [pending]
        pop     r4, r5
        ret

; heading: the method's name and the counter labels.
heading:
        sys     CLS
        movi    r0, 0x0005      ; yellow
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        lda     r0, [method]
        shlq    r0, 1
        addi    r0, names
        ld      r0, [r0]
        sys     PRINT
        movi    r0, 0x0009      ; light grey
        sys     COLOR
        movi    r0, count_text
        sys     PRINT
        movi    r0, 0x000E      ; light blue
        sys     COLOR
        movi    r0, help_text
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        ret

method:     .word 0
round_sp:   .word 0
compares:   .word 0
swaps:      .word 0
pending:    .word 0
mark_a:     .word 0
mark_b:     .word 0
sorters:    .word bubble, insertion, selection, quick
names:      .word n_bubble, n_insertion, n_selection, n_quick
n_bubble:   .asciz "BUBBLE SORT"
n_insertion: .asciz "INSERTION SORT"
n_selection: .asciz "SELECTION SORT"
n_quick:    .asciz "QUICKSORT"
title_text: .asciz "\n SORT   "
count_text: .asciz "\n compares          swaps\n"
help_text:  .asciz " knob: speed  Space: next  Esc: quit"

; 64 colours, red through yellow, green, cyan and blue to violet (RGB565)
rainbow:
        .word   0xF925, 0xF9C5, 0xFA45, 0xFAC5, 0xFB45, 0xFBC5, 0xFC45, 0xFCE5
        .word   0xFD65, 0xFDE5, 0xFE65, 0xFEE5, 0xFF65, 0xFFE5, 0xEFE5, 0xDFE5
        .word   0xCFE5, 0xB7E5, 0xA7E5, 0x97E5, 0x87E5, 0x77E5, 0x67E5, 0x57E5
        .word   0x47E5, 0x37E5, 0x2FE5, 0x2FE7, 0x2FE9, 0x2FEB, 0x2FED, 0x2FF0
        .word   0x2FF2, 0x2FF4, 0x2FF6, 0x2FF8, 0x2FFA, 0x2FFC, 0x2FFE, 0x2FBF
        .word   0x2F3F, 0x2EBF, 0x2E3F, 0x2D9F, 0x2D1F, 0x2C9F, 0x2C1F, 0x2B9F
        .word   0x2B1F, 0x2A7F, 0x29FF, 0x297F, 0x313F, 0x413F, 0x513F, 0x613F
        .word   0x713F, 0x813F, 0x913F, 0xA13F, 0xB13F, 0xC13F, 0xD13F, 0xE13F

arr:    .zero   N
