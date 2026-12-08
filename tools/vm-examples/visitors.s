; VISITORS: counts its runs in the program's save area (SAVE_READ / SAVE_WRITE). On HZI+ the
; save area is in flash, so the count survives power-off; on HZI it needs a card (no card:
; SAVE_READ answers BUSY and the program says so).
;   python3 tools/hzasm.py tools/vm-examples/visitors.s
;   build-sim/hzsim -s saves.bin tools/vm-examples/visitors.hzp

        .title  "VISITORS"

start:  movi8   r0, 0           ; save area offset 0
        movi    r1, count       ; into count
        movi8   r2, 2           ; 2 bytes
        sys     SAVE_READ
        cmpq    r0, 0
        bne     no_save         ; r0 = error

        lda     r4, [count]
        inc     r4
        sta     r4, [count]
        movi8   r0, 0
        movi    r1, count
        movi8   r2, 2
        sys     SAVE_WRITE
        cmpq    r0, 0
        bne     no_save

        movi    r0, hello_text
        sys     PRINT
        mov     r0, r4
        movi8   r1, 0           ; PRINT_NUM: unsigned decimal
        sys     PRINT_NUM
        movi    r0, end_text
        sys     PRINT
        movi8   r0, 0
        sys     EXIT

no_save: mov    r4, r0
        movi    r0, error_text
        sys     PRINT
        mov     r0, r4
        movi8   r1, 0
        sys     PRINT_NUM
        movi8   r0, '\n'
        sys     PUTC
        movi8   r0, 1
        sys     EXIT

count:      .word 0
hello_text: .asciz "HALTZ HAS RUN THIS PROGRAM\n"
end_text:   .asciz " TIMES.\n"
error_text: .asciz "NO SAVE AREA, ERROR "
