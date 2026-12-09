; JUKEBOX: old tunes (all long out of copyright) in two voices on the I/O board: the melody on
; voice A, a bass on voice B. The S3 sends each tune once (IO_NOTES); the I/O board plays it
; note by note with its own clock. The program follows along with TIME_MS and draws a piano
; roll: every frame BMP_COPY moves it 2 pixels left and the notes sounding now are drawn at the
; right edge (melody yellow, bass blue). "In the Hall of the Mountain King" is sent four times
; with shorter ticks each time, so it speeds up as in the original.
; Left / right: the previous / next tune. The knob is the volume. Esc quits.
;   python3 tools/hzasm.py tools/vm-examples/jukebox.s
;   build-sim/hzsim tools/vm-examples/jukebox.hzp

        .title  "JUKEBOX"

ROLL_TOP   = 40
ROLL_BOT   = 216            ; pitch p at y = ROLL_BOT - (p - 33) x 3
LAYERS_BMP_TEXT = 0x09
KEY_ESCAPE = 0x29
KEY_RIGHT  = 0x4F
KEY_LEFT   = 0x50
NTUNES     = 6

; note numbers (MIDI: C4 = 60)
E2 = 40
F2 = 41
Fs2 = 42
G2 = 43
A2 = 45
B2 = 47
C3 = 48
D3 = 50
E3 = 52
F3 = 53
Fs3 = 54
G3 = 55
Gs3 = 56
A3 = 57
B3 = 59
C4 = 60
Cs4 = 61
D4 = 62
E4 = 64
F4 = 65
Fs4 = 66
G4 = 67
Gs4 = 68
A4 = 69
B4 = 71
C5 = 72
D5 = 74
Ds5 = 75
E5 = 76
F5 = 77
Fs5 = 78
G5 = 79
R = 0                       ; a rest

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi8   r0, 0
        sta     r0, [tune]

play:   call    begin
frame:  call    keys
        lda     r0, [skip]
        cmpq    r0, 0
        bne     play
        sys     KNOB            ; volume
        movi8   r1, 0
        mov     r1, r0
        movi8   r0, 3
        sys     VOLUME
        call    follow          ; which notes sound now
        call    roll
        sys     FRAME
        lda     r0, [left]      ; both voices done: a pause, the next tune
        cmpq    r0, 0
        bne     frame
        movi8   r4, 90
pause:  sys     FRAME
        call    roll_blank
        call    keys
        dbnz    r4, pause
        lda     r0, [tune]
        inc     r0
        cmpi8   r0, NTUNES
        bcs     nx
        movi8   r0, 0
nx:     sta     r0, [tune]
        bra     play

; begin: tune [tune]: its title, both voices sent, the clocks of both voices reset.
begin:  push    r4, r5, r6
        movi8   r0, 0
        sta     r0, [skip]
        movi8   r0, 3
        sys     STOP
        movi8   r0, 0           ; the screen
        movi8   r1, 0
        movi    r2, 320
        movi8   r3, 240
        movi8   r4, 0
        sys     BMP_FILL
        call    staff
        lda     r6, [tune]      ; its record: name, composer, part list A, part list B
        shlq    r6, 3
        addi    r6, tunes
        movi    r0, 0x0001
        sys     COLOR
        sys     CLS
        movi    r0, 0x0005
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 1
        sys     LOCATE
        movi    r0, t_head
        sys     PRINT
        lda     r0, [tune]
        inc     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, t_of
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 3
        sys     LOCATE
        ld      r0, [r6]
        sys     PRINT
        movi    r0, 0x0009
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 4
        sys     LOCATE
        ld      r0, [r6+2]
        sys     PRINT
        movi    r0, 0x0008
        sys     COLOR
        movi8   r0, 1
        movi8   r1, 28
        sys     LOCATE
        movi    r0, t_help
        sys     PRINT
        movi    r0, 0x0001
        sys     COLOR
        movi8   r0, 0
        movi8   r1, 0
        movi8   r2, 0
        sys     TEXT_CURSOR
        movi8   r5, 0           ; voices A and B: send the parts, set up the follower
bg_v:   mov     r0, r5
        shlq    r0, 1
        add     r0, r6
        ld      r4, [r0+4]      ; the part list
        mov     r0, r5          ; follower: part list, part, note index, note end time
        shlq    r0, 3
        addi    r0, vstate
        st      r4, [r0]
        st      r4, [r0+2]
        movi8   r1, 0
        st      r1, [r0+4]
        st      r1, [r0+6]
        movi8   r1, 1           ; REPLACE on the first part
        sta     r1, [flags]
bg_p:   ldb     r2, [r4]        ; tick ms (0: the end)
        cmpq    r2, 0
        beq     bg_nv
        push    r4
        mov     r0, r5
        lda     r1, [flags]
        ldb     r3, [r4+1]      ; n
        push    r3
        ld      r3, [r4+2]      ; notes
        pop     r4
        sys     NOTES
        pop     r4
        movi8   r0, 0
        sta     r0, [flags]
        addq    r4, 4
        bra     bg_p
bg_nv:  inc     r5
        cmpq    r5, 1
        bls     bg_v
        sys     TIME_MS
        sta     r0, [t0]
        movi8   r0, 3
        sta     r0, [left]
        movi    r0, 0xFFFF      ; nothing sounding yet
        sta     r0, [now_a]
        sta     r0, [now_b]
        pop     r4, r5, r6
        ret

; follow: for each voice, the note sounding at the time now (0 = a rest or the end) into
; now_a / now_b; voices that are done clear their bit in left.
follow: push    r4, r5, r6
        sys     TIME_MS
        lda     r1, [t0]
        sub     r0, r1
        sta     r0, [t]
        movi8   r5, 0
fo_v:   mov     r6, r5
        shlq    r6, 3
        addi    r6, vstate
fo_l:   ld      r4, [r6+2]      ; the part now
        ldb     r0, [r4]
        cmpq    r0, 0
        beq     fo_end
        ld      r0, [r6+6]      ; past the end of this note?
        lda     r1, [t]
        cmp     r1, r0
        bcs     fo_cur
        ld      r1, [r6+4]      ; the next note
        ldb     r2, [r4+1]
        cmp     r1, r2
        bcs     fo_note
        addq    r4, 4           ; the part is done: the next part
        st      r4, [r6+2]
        movi8   r1, 0
        st      r1, [r6+4]
        bra     fo_l
fo_note:
        ld      r2, [r4+2]      ; its length: ticks x tick ms
        shlq    r1, 1
        add     r2, r1
        ldb     r3, [r2+1]
        ldb     r0, [r4]
        mul     r3, r0
        ld      r0, [r6+6]
        add     r0, r3
        st      r0, [r6+6]
        ld      r1, [r6+4]
        inc     r1
        st      r1, [r6+4]
        ldb     r0, [r2]        ; the note
        bra     fo_set
fo_cur: ld      r0, [r6+4]      ; still the last one
        cmpq    r0, 0
        beq     fo_none
        dec     r0
        shlq    r0, 1
        ld      r1, [r4+2]
        add     r0, r1
        ldb     r0, [r0]
        bra     fo_set
fo_none:
        movi8   r0, 0
        bra     fo_set
fo_end: movi8   r1, 1           ; done
        shl     r1, r5
        not     r1
        lda     r0, [left]
        and     r0, r1
        sta     r0, [left]
        movi8   r0, 0
fo_set: mov     r1, r5
        shlq    r1, 1
        addi    r1, now_a
        st      r0, [r1]
        inc     r5
        cmpq    r5, 1
        bhi     ff0_267
        jmp     fo_v
ff0_267:
        pop     r4, r5, r6
        ret

; roll: the roll 2 pixels left, the notes sounding now at the right edge.
roll:   push    r4, r5
        movi8   r0, 2
        movi8   r1, ROLL_TOP
        movi    r2, 318
        movi8   r3, ROLL_BOT - ROLL_TOP + 4
        movi8   r4, 0
        movi8   r5, ROLL_TOP
        sys     BMP_COPY
        call    roll_edge
        lda     r0, [now_b]     ; bass: blue
        movi8   r1, 14
        call    roll_note
        lda     r0, [now_a]     ; melody: yellow
        movi8   r1, 5
        call    roll_note
        pop     r4, r5
        ret

; roll_blank: the roll moves on with nothing new (between tunes).
roll_blank:
        push    r4, r5
        movi8   r0, 2
        movi8   r1, ROLL_TOP
        movi    r2, 318
        movi8   r3, ROLL_BOT - ROLL_TOP + 4
        movi8   r4, 0
        movi8   r5, ROLL_TOP
        sys     BMP_COPY
        call    roll_edge
        pop     r4, r5
        ret

; roll_edge: the new 2-pixel column: black, with the lines of the staff (every octave's C).
roll_edge:
        push    r4
        movi    r0, 318
        movi8   r1, ROLL_TOP
        movi8   r2, 2
        movi8   r3, ROLL_BOT - ROLL_TOP + 4
        movi8   r4, 16
        sys     BMP_FILL
        movi8   r4, C3          ; grey lines at C3, C4, C5, C6
re_l:   mov     r0, r4
        call    pitch_y
        mov     r1, r0
        movi    r0, 318
        movi8   r2, 2
        movi8   r3, 1
        push    r4
        movi8   r4, 8
        sys     BMP_FILL
        pop     r4
        addi    r4, 12
        cmpi8   r4, 84
        bls     re_l
        pop     r4
        ret

; staff: the C lines across the whole roll at the start, with their names.
staff:  push    r4, r5
        movi8   r5, C3
sf_l:   mov     r0, r5
        call    pitch_y
        mov     r1, r0
        movi8   r0, 0
        movi    r2, 320
        movi8   r3, 1
        movi8   r4, 8
        sys     BMP_FILL
        addi    r5, 12
        cmpi8   r5, 84
        bls     sf_l
        pop     r4, r5
        ret

; roll_note: note r0 (0 or 0xFFFF: none) at the right edge in colour r1.
roll_note:
        cmpq    r0, 0
        beq     rn_out
        cmpi    r0, 0xFFFF
        beq     rn_out
        push    r4
        mov     r4, r1
        call    pitch_y
        mov     r1, r0
        addq    r1, -1
        movi    r0, 318
        movi8   r2, 2
        movi8   r3, 3
        sys     BMP_FILL
        pop     r4
rn_out: ret

; pitch_y: r0 = the roll's y for note r0.
pitch_y:
        push    r1
        addi    r0, -33
        movi8   r1, 3
        mul     r0, r1
        neg     r0
        addi    r0, ROLL_BOT
        pop     r1
        ret

; keys: left / right change the tune, Esc quits.
keys:   sys     KEY_GET
        cmpq    r1, 0
        beq     ky_out
        cmpi8   r1, KEY_ESCAPE
        bne     ky_r
        movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT
ky_r:   cmpi8   r1, KEY_RIGHT
        bne     ky_l
        lda     r0, [tune]
        inc     r0
        cmpi8   r0, NTUNES
        bcs     ky_set
        movi8   r0, 0
        bra     ky_set
ky_l:   cmpi8   r1, KEY_LEFT
        bne     keys
        lda     r0, [tune]
        dec     r0
        bpl     ky_set
        movi8   r0, NTUNES - 1
ky_set: sta     r0, [tune]
        movi8   r0, 1
        sta     r0, [skip]
        bra     keys
ky_out: ret

tune:       .word 0
skip:       .word 0
flags:      .word 0
left:       .word 0
t0:         .word 0
t:          .word 0
now_a:      .word 0
now_b:      .word 0
vstate:     .zero 16            ; per voice: part list, part, note index, note end (ms)
t_head:     .asciz "JUKEBOX  tune "
t_of:       .asciz " of 6"
t_help:     .asciz "<- -> another tune   knob: volume"

; tunes: name, composer, part list of voice A, part list of voice B.
; A part list: (tick ms u8, notes u8, address of the notes u16) ..., then 0.
tunes:      .word n_king, c_king, king_a, king_b
            .word n_elise, c_elise, elise_a, elise_b
            .word n_minuet, c_minuet, minuet_a, minuet_b
            .word n_green, c_green, green_a, green_b
            .word n_kleine, c_kleine, kleine_a, kleine_b
            .word n_twinkle, c_twinkle, twinkle_a, twinkle_b

n_king:     .asciz "In the Hall of the Mountain King"
c_king:     .asciz "Edvard Grieg, 1875 (it speeds up!)"
king_a:     .byte 150, KING_N
            .word king
            .byte 120, KING_N
            .word king
            .byte 95, KING_N
            .word king
            .byte 72, KING_N
            .word king
            .byte 0
king_b:     .byte 150, KBASS_N
            .word kbass
            .byte 120, KBASS_N
            .word kbass
            .byte 95, KBASS_N
            .word kbass
            .byte 72, KBASS_N
            .word kbass
            .byte 0
king:       .byte B3, 1, Cs4, 1, D4, 1, E4, 1, Fs4, 1, D4, 1, Fs4, 2
            .byte F4, 1, Cs4, 1, F4, 2, E4, 1, C4, 1, E4, 2
            .byte B3, 1, Cs4, 1, D4, 1, E4, 1, Fs4, 1, D4, 1, Fs4, 1, B4, 1
            .byte A4, 1, Fs4, 1, D4, 1, Fs4, 1, A4, 4
KING_N = ($ - king) // 2
kbass:      .byte B2, 1, Fs2, 1, B2, 1, Fs2, 1, B2, 1, Fs2, 1, B2, 1, Fs2, 1
            .byte B2, 1, Fs2, 1, B2, 1, Fs2, 1, C3, 1, G2, 1, C3, 1, G2, 1
            .byte B2, 1, Fs2, 1, B2, 1, Fs2, 1, B2, 1, Fs2, 1, B2, 1, Fs2, 1
            .byte D3, 1, A2, 1, D3, 1, A2, 1, B2, 4
KBASS_N = ($ - kbass) // 2

n_elise:    .asciz "Fur Elise"
c_elise:    .asciz "Ludwig van Beethoven, 1810"
elise_a:    .byte 160, ELISE_N
            .word elise
            .byte 0
elise_b:    .byte 160, EBASS_N
            .word ebass
            .byte 0
elise:      .byte E5, 1, Ds5, 1, E5, 1, Ds5, 1, E5, 1, B4, 1, D5, 1, C5, 1, A4, 3
            .byte C4, 1, E4, 1, A4, 1, B4, 3, E4, 1, Gs4, 1, B4, 1, C5, 3
            .byte E4, 1, E5, 1, Ds5, 1, E5, 1, Ds5, 1, E5, 1, B4, 1, D5, 1, C5, 1, A4, 3
            .byte C4, 1, E4, 1, A4, 1, B4, 3, E4, 1, C5, 1, B4, 1, A4, 4
            .byte E5, 1, Ds5, 1, E5, 1, Ds5, 1, E5, 1, B4, 1, D5, 1, C5, 1, A4, 3
            .byte C4, 1, E4, 1, A4, 1, B4, 3, E4, 1, Gs4, 1, B4, 1, C5, 3
            .byte E4, 1, E5, 1, Ds5, 1, E5, 1, Ds5, 1, E5, 1, B4, 1, D5, 1, C5, 1, A4, 3
            .byte C4, 1, E4, 1, A4, 1, B4, 3, E4, 1, C5, 1, B4, 1, A4, 6
ELISE_N = ($ - elise) // 2
ebass:      .byte R, 9, A2, 1, E3, 1, A3, 1, R, 3, E2, 1, E3, 1, Gs3, 1, R, 3
            .byte A2, 1, E3, 1, A3, 1, R, 9, A2, 1, E3, 1, A3, 1, R, 3, E2, 1, E3, 1, Gs3, 1, A3, 4
            .byte R, 9, A2, 1, E3, 1, A3, 1, R, 3, E2, 1, E3, 1, Gs3, 1, R, 3
            .byte A2, 1, E3, 1, A3, 1, R, 9, A2, 1, E3, 1, A3, 1, R, 3, E2, 1, E3, 1, Gs3, 1, A3, 6
EBASS_N = ($ - ebass) // 2

n_minuet:   .asciz "Minuet in G"
c_minuet:   .asciz "Christian Petzold, 1725"
minuet_a:   .byte 170, MIN_N
            .word minuet
            .byte 0
minuet_b:   .byte 170, MBASS_N
            .word mbass
            .byte 0
minuet:     .byte D5, 2, G4, 1, A4, 1, B4, 1, C5, 1, D5, 2, G4, 2, G4, 2
            .byte E5, 2, C5, 1, D5, 1, E5, 1, Fs5, 1, G5, 2, G4, 2, G4, 2
            .byte C5, 2, D5, 1, C5, 1, B4, 1, A4, 1, B4, 2, C5, 1, B4, 1, A4, 1, G4, 1
            .byte Fs4, 2, G4, 1, A4, 1, B4, 1, G4, 1, A4, 6
            .byte D5, 2, G4, 1, A4, 1, B4, 1, C5, 1, D5, 2, G4, 2, G4, 2
            .byte E5, 2, C5, 1, D5, 1, E5, 1, Fs5, 1, G5, 2, G4, 2, G4, 2
            .byte C5, 2, D5, 1, C5, 1, B4, 1, A4, 1, B4, 2, C5, 1, B4, 1, A4, 1, G4, 1
            .byte A4, 2, B4, 1, A4, 1, G4, 1, Fs4, 1, G4, 6
MIN_N = ($ - minuet) // 2
mbass:      .byte G3, 4, A3, 2, B3, 6, C4, 6, B3, 6, A3, 6, G3, 6, D3, 6, D3, 2, C3, 2, B2, 2
            .byte G3, 4, A3, 2, B3, 6, C4, 6, B3, 6, A3, 6, G3, 6, D3, 6, G2, 6
MBASS_N = ($ - mbass) // 2

n_green:    .asciz "Greensleeves"
c_green:    .asciz "English folk song, 16th century"
green_a:    .byte 130, GREEN_N
            .word green
            .byte 0
green_b:    .byte 130, GBASS_N
            .word gbass
            .byte 0
green:      .byte A4, 2
            .byte C5, 4, D5, 2, E5, 3, F5, 1, E5, 2, D5, 4, B4, 2, G4, 3, A4, 1, B4, 2
            .byte C5, 4, A4, 2, A4, 3, Gs4, 1, A4, 2, B4, 4, Gs4, 2, E4, 4, A4, 2
            .byte C5, 4, D5, 2, E5, 3, F5, 1, E5, 2, D5, 4, B4, 2, G4, 3, A4, 1, B4, 2
            .byte C5, 3, B4, 1, A4, 2, Gs4, 3, Fs4, 1, Gs4, 2, A4, 6, A4, 6
            .byte G5, 6, G5, 3, Fs5, 1, E5, 2, D5, 4, B4, 2, G4, 3, A4, 1, B4, 2
            .byte C5, 4, A4, 2, A4, 3, Gs4, 1, A4, 2, B4, 4, Gs4, 2, E4, 6
            .byte G5, 6, G5, 3, Fs5, 1, E5, 2, D5, 4, B4, 2, G4, 3, A4, 1, B4, 2
            .byte C5, 3, B4, 1, A4, 2, Gs4, 3, Fs4, 1, Gs4, 2, A4, 6, A4, 6
GREEN_N = ($ - green) // 2
gbass:      .byte R, 2, A2, 6, G2, 6, A2, 6, E2, 6, A2, 6, G2, 6, E2, 6, A2, 12
            .byte C3, 6, G2, 6, A2, 6, E2, 6, C3, 6, G2, 6, E2, 6, A2, 12
GBASS_N = ($ - gbass) // 2

n_kleine:   .asciz "Eine kleine Nachtmusik"
c_kleine:   .asciz "Wolfgang Amadeus Mozart, 1787"
kleine_a:   .byte 140, KL_N
            .word kleine
            .byte 0
kleine_b:   .byte 140, KBS_N
            .word kbs
            .byte 0
kleine:     .byte G4, 2, R, 1, D4, 1, G4, 2, R, 1, D4, 1, G4, 1, D4, 1, G4, 1, B4, 1, D5, 4
            .byte C5, 2, R, 1, A4, 1, C5, 2, R, 1, A4, 1, C5, 1, A4, 1, Fs4, 1, A4, 1, D4, 4
            .byte G4, 2, R, 1, D4, 1, G4, 2, R, 1, D4, 1, G4, 1, D4, 1, G4, 1, B4, 1, D5, 4
            .byte C5, 2, R, 1, A4, 1, C5, 2, R, 1, A4, 1, C5, 1, A4, 1, Fs4, 1, A4, 1, G4, 4
KL_N = ($ - kleine) // 2
kbs:        .byte G2, 2, R, 2, G2, 2, R, 2, G2, 1, G2, 1, G2, 1, G2, 1, G2, 4
            .byte D3, 2, R, 2, D3, 2, R, 2, D3, 1, D3, 1, D3, 1, D3, 1, D3, 4
            .byte G2, 2, R, 2, G2, 2, R, 2, G2, 1, G2, 1, G2, 1, G2, 1, G2, 4
            .byte D3, 2, R, 2, D3, 2, R, 2, D3, 1, D3, 1, D3, 1, D3, 1, G2, 4
KBS_N = ($ - kbs) // 2

n_twinkle:  .asciz "Twinkle, Twinkle, Little Star"
c_twinkle:  .asciz "French folk tune, 1761"
twinkle_a:  .byte 220, TW_N
            .word twinkle
            .byte 0
twinkle_b:  .byte 220, TWB_N
            .word twb
            .byte 0
twinkle:    .byte C4, 1, C4, 1, G4, 1, G4, 1, A4, 1, A4, 1, G4, 2
            .byte F4, 1, F4, 1, E4, 1, E4, 1, D4, 1, D4, 1, C4, 2
            .byte G4, 1, G4, 1, F4, 1, F4, 1, E4, 1, E4, 1, D4, 2
            .byte G4, 1, G4, 1, F4, 1, F4, 1, E4, 1, E4, 1, D4, 2
            .byte C4, 1, C4, 1, G4, 1, G4, 1, A4, 1, A4, 1, G4, 2
            .byte F4, 1, F4, 1, E4, 1, E4, 1, D4, 1, D4, 1, C4, 2
TW_N = ($ - twinkle) // 2
twb:        .byte C3, 2, E3, 2, F3, 2, E3, 2, D3, 2, C3, 2, G2, 2, C3, 2
            .byte E3, 2, D3, 2, C3, 2, G2, 2, E3, 2, D3, 2, C3, 2, G2, 2
            .byte C3, 2, E3, 2, F3, 2, E3, 2, D3, 2, C3, 2, G2, 2, C3, 2
TWB_N = ($ - twb) // 2
