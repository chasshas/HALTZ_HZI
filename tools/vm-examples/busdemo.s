; BUSDEMO: one key, one character, one beep (docs/hziplus-v1.md section 5, "BUS DEMO").
; Every key press sends only tiny messages: the key comes in (Bluetooth, then the I/O link), one
; character goes out (GPU link: TEXT_PUT and PRESENT) and one short tone (I/O link). With the
; bus knob at VISIBLE speed a visitor can follow a single key through the whole computer.
; Nobody typing for 3 seconds: it types "HZI+ HALTZ " by itself, one character every second.
; Esc ends it.
;   python3 tools/hzasm.py tools/vm-examples/busdemo.s
;   build-sim/hzsim -k "hello" tools/vm-examples/busdemo.hzp

        .title  "BUSDEMO"

        sys     CLS
        movi    r0, 0x0005      ; yellow on the backdrop
        sys     COLOR
        movi    r0, heading
        sys     PRINT
        movi    r0, 0x0009      ; light grey
        sys     COLOR
        movi    r0, intro
        sys     PRINT
        movi    r0, 0x0001      ; white for what is typed
        sys     COLOR
        movi8   r6, 0           ; next character of the self-typed text
        movi8   r5, 180         ; frames until it types by itself (3 s)

loop:   sys     KEY_GET         ; r0 char, r1 usage (0 = none)
        cmpq    r1, 0
        beq     idle
        cmpi8   r1, 0x29        ; Esc
        beq     quit
        cmpq    r0, 0           ; arrows, F keys: no character
        beq     loop
        bsr     show
        movi8   r5, 180
        bra     loop

idle:   sys     FRAME
        dbnz    r5, loop
        movi    r3, auto        ; nobody there: type the next character ourselves
        add     r3, r6
        ldb     r0, [r3]
        cmpq    r0, 0
        bne     auto_ch
        movi8   r6, 0           ; end of the text: from the start
        movi    r3, auto
        ldb     r0, [r3]
auto_ch: inc    r6
        bsr     show
        movi8   r5, 60          ; the next one in a second
        bra     loop

; show r0: the character on the screen (one TEXT_PUT, one PRESENT) and one short beep.
show:   sys     PUTC
        movi8   r0, 0           ; voice A
        movi    r1, 880         ; Hz
        movi8   r2, 40          ; ms
        sys     TONE
        sys     FRAME
        ret

quit:   movi8   r0, 0
        sys     EXIT

heading: .asciz "BUS DEMO\n\n"
intro:   .asciz "Each key: one character, one beep.\nTurn the BUS knob down and follow\nthe LEDs from the key to the screen.\nEsc ends.\n\n"
auto:    .asciz "HZI+ HALTZ "
