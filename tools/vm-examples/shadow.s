; SHADOW: a black-and-white video, like the shadow-art music videos that demo makers play on
; every old computer. The video (tools/gen_video.py: a clip drawn by code, or any video through
; ffmpeg) is attached to the program image: far bigger than the VM's 64 KB, so the program
; reads it frame by frame with DATA_READ, out of the S3's flash. Each frame is only the changes
; from the one before, as runs of black and white: one BMP_FILL each. The panel counts frames,
; runs and bytes; the tune plays on the I/O board. Space pauses, Esc quits; it plays again
; from the start when it ends.
;   python3 tools/gen_video.py                      (the clip; --video FILE for your own)
;   python3 tools/hzasm.py tools/vm-examples/shadow.s
;   build-sim/hzsim tools/vm-examples/shadow.hzp

        .title  "SHADOW"
        .attach "shadow/clip.hzv"

BUF        = 0x8000         ; one frame of the stream (up to 24000 bytes)
WHITE      = 1
BLACK      = 16             ; opaque black
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_SPACE  = 0x2C

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        sys     DATA_SIZE       ; r0 low, r1 high
        or      r0, r1
        bne     have
        movi    r0, t_none
        sys     PRINT
        movi    r0, 3000
        sys     SLEEP_MS
        movi8   r0, 1
        sys     EXIT
have:   movi8   r0, 0           ; the header
        movi8   r1, 0
        movi    r2, head
        movi8   r3, 16
        sys     DATA_READ
        lda     r0, [head + 4]  ; width, height, scale: where the picture goes
        ldba    r2, [head + 12]
        sta     r2, [scale]
        mul     r0, r2
        neg     r0
        addi    r0, 320
        shrq    r0, 1
        sta     r0, [xoff]
        lda     r0, [head + 6]
        mul     r0, r2
        sta     r0, [ph]
        neg     r0
        addi    r0, 240
        shrq    r0, 1
        sta     r0, [yoff]
        lda     r0, [head + 4]
        mul     r0, r2
        sta     r0, [pw]
        ldba    r3, [head + 14] ; the tune: n notes after the header
        sta     r3, [nnotes]
        cmpq    r3, 0
        beq     replay
        movi8   r0, 16
        movi8   r1, 0
        movi    r2, notes
        shlq    r3, 1
        sys     DATA_READ

replay: movi8   r0, 0           ; from the start: black picture, the tune, the clock
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        push    r4
        movi8   r4, BLACK
        sys     BMP_FILL
        pop     r4
        movi8   r0, 0
        sta     r0, [frame]
        sta     r0, [paused]
        lda     r0, [nnotes]    ; data offset of frame 0: 16 + 2 x notes
        shlq    r0, 1
        addi    r0, 16
        sta     r0, [off]
        movi8   r0, 0
        sta     r0, [off + 2]
        call    tune
        call    panel
        sys     TIME_MS
        sta     r0, [due]
        sta     r1, [due + 2]

next:   lda     r0, [frame]     ; the end: again
        lda     r1, [head + 10]
        cmp     r0, r1
        bcs     more
        sys     FRAME
        movi    r0, 1500
        sys     SLEEP_MS
        bra     replay
more:   lda     r0, [off]       ; n = the frame's length
        lda     r1, [off + 2]
        movi    r2, flen
        movi8   r3, 2
        sys     DATA_READ
        lda     r0, [off]       ; the frame itself
        lda     r1, [off + 2]
        addq    r0, 2
        bcc     m_hi
        inc     r1
m_hi:   movi    r2, BUF
        lda     r3, [flen]
        sys     DATA_READ
        cmpq    r0, 0
        beq     m_ok
        movi8   r0, 2           ; the stream is broken
        sys     EXIT
m_ok:   lda     r0, [off]       ; the offset of the next one
        lda     r1, [off + 2]
        lda     r2, [flen]
        addq    r2, 2
        add     r0, r2
        movi8   r2, 0
        adc     r1, r2
        sta     r0, [off]
        sta     r1, [off + 2]
        call    draw
        lda     r0, [frame]
        inc     r0
        sta     r0, [frame]
        lda     r0, [due]       ; the time this frame is due: one period later
        lda     r1, [due + 2]
        lda     r2, [head + 8]
        add     r0, r2
        movi8   r2, 0
        adc     r1, r2
        sta     r0, [due]
        sta     r1, [due + 2]
        movi8   r0, 0
        sta     r0, [shown]
wait:   call    keys
        lda     r0, [paused]    ; paused: the clock starts again from now
        cmpq    r0, 0
        beq     w_time
        sys     FRAME
        sys     TIME_MS
        sta     r0, [due]
        sta     r1, [due + 2]
        bra     wait
w_time: sys     TIME_MS         ; early: show it and wait; late: go on drawing
        lda     r2, [due]
        lda     r3, [due + 2]
        sub     r0, r2
        sbc     r1, r3
        bpl     w_due
        sys     FRAME
        movi8   r0, 1
        sta     r0, [shown]
        bra     wait
w_due:  lda     r0, [shown]
        cmpq    r0, 0
        bne     w_stats
        lda     r0, [frame]     ; behind: a picture every 4 frames anyway
        andi    r0, 3
        bne     w_next
        sys     FRAME
w_stats:
        call    stats
w_next: jmp     next

; draw: the frame in BUF: rows, segments, runs.
draw:   push    r4, r5, r6, r7
        movi    r7, BUF
dr_row: ldb     r0, [r7]        ; y (0xFF: the end)
        inc     r7
        cmpi8   r0, 0xFF
        bne     dr_y
        pop     r4, r5, r6, r7
        ret
dr_y:   lda     r1, [scale]
        mul     r0, r1
        lda     r1, [yoff]
        add     r0, r1
        sta     r0, [ry]
dr_seg: ldb     r0, [r7]        ; x (0xFF: the end of the row)
        inc     r7
        cmpi8   r0, 0xFF
        beq     dr_row
        lda     r1, [scale]
        mul     r0, r1
        lda     r1, [xoff]
        add     r0, r1
        mov     r5, r0          ; r5 = x on the screen
        ldb     r6, [r7]        ; colour of the first run, runs
        inc     r7
        mov     r0, r6
        shrq    r6, 1
        andi    r0, 1
        movi8   r4, BLACK
        cmpq    r0, 0
        beq     dr_c
        movi8   r4, WHITE
dr_c:   cmpq    r6, 0
        beq     dr_seg
dr_run: ldb     r2, [r7]        ; a run: BMP_FILL x, y, length x scale, scale, colour
        inc     r7
        lda     r3, [scale]
        mul     r2, r3
        beq     dr_skip
        mov     r0, r5
        lda     r1, [ry]
        add     r5, r2
        sys     BMP_FILL
        lda     r0, [runs]
        inc     r0
        sta     r0, [runs]
dr_skip:
        xori    r4, WHITE ^ BLACK
        dbnz    r6, dr_run
        bra     dr_seg

; keys: Space pauses (the tune stops), Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     k_out
        cmpi8   r1, KEY_ESCAPE
        bne     k_sp
        movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT
k_sp:   cmpi8   r1, KEY_SPACE
        bne     keys
        lda     r0, [paused]
        xori    r0, 1
        sta     r0, [paused]
        movi8   r0, 1
        sys     STOP
        bra     keys
k_out:  ret

; tune: the clip's notes on voice A.
tune:   lda     r0, [nnotes]
        cmpq    r0, 0
        beq     tn_out
        push    r4
        mov     r4, r0
        movi8   r0, 0
        movi8   r1, 1           ; REPLACE
        ldba    r2, [head + 13]
        movi    r3, notes
        sys     NOTES
        pop     r4
tn_out: ret

; panel: the title for the first seconds (it goes with the first stats).
panel:  movi    r0, 0x1001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        sys     LOCATE
        movi    r0, t_title
        sys     PRINT
        movi8   r0, 0
        sta     r0, [runs]
        jmp     hide

; stats: frame, runs drawn since the last stats, the data offset, on the bottom row; the
; title goes after 3 s.
stats:  movi    r0, 0x1009
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        movi    r0, t_frame
        sys     PRINT
        lda     r0, [frame]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_runs
        sys     PRINT
        lda     r0, [runs]
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_at
        sys     PRINT
        lda     r0, [off + 2]
        movi8   r1, 2
        sys     PRINT_NUM
        lda     r0, [off]
        movi8   r1, 2
        sys     PRINT_NUM
        movi    r0, t_tail
        sys     PRINT
        movi8   r0, 0
        sta     r0, [runs]
        lda     r0, [frame]
        cmpi8   r0, 45
        bne     hide
        movi    r0, 0x0001      ; the title goes
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        sys     LOCATE
        movi    r0, t_clear
        sys     PRINT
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

head:       .zero 16            ; "HZV1", w, h, ms a frame, frames, scale, tick, notes, 0
scale:      .word 2
xoff:       .word 0
yoff:       .word 0
pw:         .word 0
ph:         .word 0
ry:         .word 0
frame:      .word 0
flen:       .word 0
off:        .word 0, 0
due:        .word 0, 0
paused:     .word 0
shown:      .word 0
runs:       .word 0
nnotes:     .word 0
t_none:     .asciz "No video attached: see tools/gen_video.py\n"
t_title:    .asciz " SHADOW  video from flash, 1 bit "
t_clear:    .asciz "                                 "
t_frame:    .asciz " frame "
t_runs:     .asciz "  runs "
t_at:       .asciz "  at 0x"
t_tail:     .asciz "   "
notes:      .zero 512
