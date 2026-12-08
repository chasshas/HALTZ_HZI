; SPIN: an endless loop, for the halt test and a speed measurement. Each second it prints
; how many thousand instructions ran (the inner loop is 2 instructions a round). Stop it with
; the BOOT button (or Ctrl+Alt+Backspace); C in the monitor carries on.
;   build-host/hzrun -n 30000000 tools/vm-examples/spin.hzp

        .title  "SPIN"

start:  movi    r0, intro
        sys     PRINT
        sys     TIME_MS         ; r0 = ms (low 16 bits), r1 = high
        mov     r6, r0          ; r6 = when this second started
        movi8   r4, 0           ; r4 = rounds of the outer loop this second
outer:  movi    r5, 1000
inner:  nop
        dbnz    r5, inner       ; 1000 x (nop + dbnz) = 2000 instructions
        inc     r4
        sys     TIME_MS
        mov     r2, r0
        sub     r2, r6          ; ms since the second started (wraps correctly)
        cmpi    r2, 1000
        bcs     outer           ; not a second yet
        mov     r6, r0
        mov     r0, r4
        shlq    r0, 1           ; r4 x 2000 instructions = (r4 x 2) thousand
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, per_second
        sys     PRINT
        movi8   r4, 0
        bra     outer

intro:      .asciz "SPIN: BOOT halts, C continues\n"
per_second: .asciz " k instructions/s\n"
