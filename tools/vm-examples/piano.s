; PIANO: two octaves of keys (C4 to B5) on the bitmap layer. The digit keys 1-9 and 0 play
; the white keys; every letter plays a note of the C major pentatonic scale (any letters
; sound good together). The key lights up and the note's name and frequency show. The stick
; is a theremin on the second voice (left low, right high); the knob is the volume.
; Nobody playing for 5 s: it plays Beethoven's Ode to Joy by itself, melody on voice A with
; the keys lighting up, bass on voice B, until a key is pressed. Shows the I/O module: the
; sound, the stick, the knob. Esc: quit.
;   python3 tools/hzasm.py tools/vm-examples/piano.s
;   build-sim/hzsim tools/vm-examples/piano.hzp

        .title  "PIANO"

LAYERS_BMP_TEXT = 0x09
X0         = 6              ; the left edge of the keyboard
KEY_Y      = 110
WHITE_W    = 22             ; 14 white keys of 22 pixels
WHITE_H    = 120
BLACK_W    = 14
BLACK_H    = 72
C_WHITE    = 1              ; colours
C_BLACK    = 16             ; opaque black
C_LIT_WHITE = 5             ; yellow
C_LIT_BLACK = 10            ; orange
C_MARK     = 7              ; magenta
MARK_Y     = 96
NOTE_ROW   = 9              ; the note's name and frequency
LOW_NOTE   = 60             ; C4, the leftmost key
NONE       = 0xFFFF
EIGHTH     = 180            ; ms, the demo's tempo
IDLE_DEMO  = 300            ; frames without input before the demo
KEY_ESCAPE = 0x29

start:  sys     GFX_INIT
        movi8   r0, LAYERS_BMP_TEXT
        sys     LAYERS
        movi    r0, 0x0005
        sys     COLOR
        movi    r0, title_text
        sys     PRINT
        movi    r0, 0x000E
        sys     COLOR
        movi    r0, help_text
        sys     PRINT
        call    hide
        call    draw_keyboard
        movi    r0, NONE
        sta     r0, [lit]
        movi    r0, 0x0100      ; no knob value yet
        sta     r0, [old_knob]

main:   sys     FRAME
keys:   sys     KEY_GET         ; r0 char, r1 usage
        cmpq    r1, 0
        beq     stick
        cmpi8   r1, KEY_ESCAPE
        bne     key_map
        jmp     quit
key_map:
        call    char_to_key     ; r0 = key 0..23 or NONE
        cmpi    r0, NONE
        beq     keys
        push    r0
        call    player
        pop     r0
        call    play_key
        bra     keys

stick:  sys     STICK           ; r0 x (-1000..1000)
        mov     r2, r0
        cmpq    r2, 0
        bge     st_abs
        neg     r2
st_abs: cmpi    r2, 150
        bls     st_off
        push    r0
        call    player
        pop     r0
        call    theremin
        bra     knob
st_off: lda     r0, [thereminning]
        cmpq    r0, 0
        beq     knob
        movi8   r0, 0
        sta     r0, [thereminning]
        movi8   r0, 2           ; voice B off
        sys     STOP
        call    clear_mark

knob:   sys     KNOB            ; the volume
        lda     r1, [old_knob]
        cmp     r0, r1
        beq     timers
        sta     r0, [old_knob]
        mov     r1, r0          ; 64 + knob x 3 / 4: never quite silent
        movi8   r0, 3
        mul     r1, r0
        shrq    r1, 2
        addi    r1, 64
        sys     VOLUME          ; r0 = 3: both voices

timers: lda     r0, [lit_t]     ; a lit key goes out
        cmpq    r0, 0
        beq     demo
        dec     r0
        sta     r0, [lit_t]
        bne     demo
        call    unlight

demo:   lda     r0, [demo_on]
        cmpq    r0, 0
        beq     idle
        call    demo_step
        jmp     main
idle:   lda     r0, [idle_t]
        inc     r0
        sta     r0, [idle_t]
        cmpi    r0, IDLE_DEMO
        bcs     to_main
        call    demo_start
to_main:
        jmp     main

quit:   movi8   r0, 3
        sys     STOP
        movi8   r0, 0
        sys     EXIT

; char_to_key: r0 = the key (0 = C4 .. 23 = B5) for character r0, or NONE.
char_to_key:
        cmpi8   r0, '0'
        bne     ck_digit
        movi8   r0, 9
        bra     ck_white
ck_digit:
        cmpi8   r0, '1'
        bcs     ck_letter
        cmpi8   r0, '9' + 1
        bcc     ck_letter
        addi    r0, -'1'
ck_white:
        addi    r0, whites
        ldb     r0, [r0]
        ret
ck_letter:
        ori     r0, 0x20        ; lower case
        cmpi8   r0, 'a'
        bcs     ck_none
        cmpi8   r0, 'z' + 1
        bcc     ck_none
        addi    r0, -'a'
        movi8   r1, 10
        modu    r0, r1
        addi    r0, pentatonic
        ldb     r0, [r0]
        ret
ck_none:
        movi    r0, NONE
        ret

; player: someone is playing: the idle time restarts and the demo stops.
player: movi8   r0, 0
        sta     r0, [idle_t]
        lda     r0, [demo_on]
        cmpq    r0, 0
        beq     pl_out
        movi8   r0, 0
        sta     r0, [demo_on]
        movi8   r0, 3
        sys     STOP
        call    unlight
        movi8   r0, 0           ; the demo line goes
        movi8   r1, 29
        sys     LOCATE
        movi    r0, blank_text
        sys     PRINT
        call    hide
pl_out: ret

; play_key: key r0 sounds on voice A, lights up and is named.
play_key:
        push    r4
        mov     r4, r0
        addi    r0, LOW_NOTE
        call    note_hz
        mov     r1, r0
        movi8   r0, 0
        movi    r2, 400
        sys     TONE
        mov     r0, r4
        call    light
        movi8   r0, 24
        sta     r0, [lit_t]
        mov     r0, r4
        addi    r0, LOW_NOTE
        call    show_note
        pop     r4
        ret

; theremin: voice B at 600 Hz + x * 2 / 5 (200 .. 1000 Hz); a mark over the keys.
theremin:
        push    r4
        mov     r4, r0
        movi8   r0, 1
        sta     r0, [thereminning]
        mov     r1, r4
        shlq    r1, 1
        movi8   r0, 5
        divs    r1, r0
        addi    r1, 600
        push    r1
        movi8   r0, 1           ; voice B, 80 ms: the next frame keeps it going
        movi8   r2, 80
        sys     TONE
        call    clear_mark
        mov     r0, r4          ; mark at 160 + x * 3 / 20
        movi8   r1, 3
        mul     r0, r1
        movi8   r1, 20
        divs    r0, r1
        addi    r0, 160 - 2
        movi8   r1, MARK_Y
        movi8   r2, 5
        movi8   r3, 6
        movi8   r4, C_MARK
        sys     BMP_FILL
        movi8   r0, 2
        movi8   r1, NOTE_ROW
        sys     LOCATE
        movi    r0, 0x0007
        sys     COLOR
        movi    r0, theremin_text
        sys     PRINT
        pop     r0
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, hz_text
        sys     PRINT
        call    hide
        pop     r4
        ret

clear_mark:
        push    r4
        movi8   r0, X0
        movi8   r1, MARK_Y
        movi    r2, 14 * WHITE_W
        movi8   r3, 6
        movi8   r4, 0
        sys     BMP_FILL
        pop     r4
        ret

; show_note: "NOTE  A4  440 Hz" for MIDI note r0.
show_note:
        push    r4
        mov     r4, r0
        movi8   r0, 2
        movi8   r1, NOTE_ROW
        sys     LOCATE
        movi    r0, 0x0001
        sys     COLOR
        movi    r0, note_text
        sys     PRINT
        mov     r0, r4          ; the name: names[note % 12], two characters
        movi8   r1, 12
        modu    r0, r1
        shlq    r0, 1
        addi    r0, names
        ldb     r1, [r0+1]      ; ' ' or '#'
        ldb     r0, [r0]
        push    r1
        sys     PUTC
        pop     r0
        push    r0
        cmpi8   r0, '#'
        bne     sn_oct
        sys     PUTC
sn_oct: mov     r0, r4          ; the octave: note / 12 - 1
        movi8   r1, 12
        divu    r0, r1
        dec     r0
        movi8   r1, 0
        sys     PRINT_NUM
        pop     r0              ; one space more after a plain note: the same width
        cmpi8   r0, '#'
        beq     sn_hz
        movi8   r0, ' '
        sys     PUTC
sn_hz:  movi8   r0, ' '
        sys     PUTC
        sys     PUTC
        mov     r0, r4
        call    note_hz
        movi8   r1, 0
        sys     PRINT_NUM
        movi    r0, hz_text
        sys     PRINT
        call    hide
        pop     r4
        ret

; note_hz: r0 = the frequency of MIDI note r0 (36..84).
note_hz:
        addi    r0, -36
        shlq    r0, 1
        addi    r0, hz_table
        ld      r0, [r0]
        ret

; ---- the keyboard ----

draw_keyboard:
        push    r4
        movi8   r4, 0
dk_loop:
        mov     r0, r4
        movi8   r1, 0
        call    paint_one
        inc     r4
        cmpi8   r4, 24
        bcs     dk_loop
        movi8   r4, 0           ; the black keys again, over the white ones
dk_black:
        mov     r0, r4
        call    is_black
        cmpq    r0, 0
        beq     dk_next
        mov     r0, r4
        movi8   r1, 0
        call    paint_one
dk_next:
        inc     r4
        cmpi8   r4, 24
        bcs     dk_black
        pop     r4
        ret

; is_black: r0 = 1 if key r0 is a black key.
is_black:
        movi8   r1, 12
        modu    r0, r1
        addi    r0, kinds
        ldb     r0, [r0]
        ret

; paint: key r0 in colour r1 (0: its own); a white key gets its black neighbours back.
paint:  push    r4, r5
        mov     r4, r0
        mov     r5, r1
        call    paint_one
        mov     r0, r4
        call    is_black
        cmpq    r0, 0
        bne     pa_out
        mov     r0, r4          ; the black key on the left
        dec     r0
        call    paint_black
        mov     r0, r4          ; and on the right
        inc     r0
        call    paint_black
pa_out: pop     r4, r5
        ret

; paint_black: key r0 if it exists and is black, lit if it is the lit key.
paint_black:
        push    r4
        mov     r4, r0
        cmpi8   r4, 24          ; -1 is 0xFFFF: out too
        bcc     pb_out
        call    is_black
        cmpq    r0, 0
        beq     pb_out
        movi8   r1, 0
        lda     r0, [lit]
        cmp     r0, r4
        bne     pb_draw
        movi8   r1, C_LIT_BLACK
pb_draw:
        mov     r0, r4
        call    paint_one
pb_out: pop     r4
        ret

; paint_one: only key r0, colour r1 (0: its own).
paint_one:
        push    r4, r5
        mov     r5, r1
        movi8   r2, 0           ; the octave's first white key: 0 or 7
        cmpi8   r0, 12
        bcs     po_oct
        addi    r0, -12
        movi8   r2, 7
po_oct: mov     r1, r0
        addi    r1, positions
        ldb     r1, [r1]
        add     r2, r1          ; the white key number (left of a black key)
        addi    r0, kinds
        ldb     r1, [r0]
        movi8   r0, WHITE_W
        mul     r0, r2
        addi    r0, X0
        cmpq    r1, 0
        bne     po_black
        movi8   r2, WHITE_W - 1
        movi8   r3, WHITE_H
        movi8   r4, C_WHITE
        bra     po_draw
po_black:
        addi    r0, WHITE_W - BLACK_W // 2
        movi8   r2, BLACK_W
        movi8   r3, BLACK_H
        movi8   r4, C_BLACK
po_draw:
        cmpq    r5, 0
        beq     po_fill
        mov     r4, r5
po_fill:
        movi8   r1, KEY_Y
        sys     BMP_FILL
        pop     r4, r5
        ret

; light: key r0 lit (the one lit before goes out).
light:  push    r4
        mov     r4, r0
        call    unlight
        sta     r4, [lit]
        mov     r0, r4
        call    is_black
        movi8   r1, C_LIT_WHITE
        cmpq    r0, 0
        beq     li_draw
        movi8   r1, C_LIT_BLACK
li_draw:
        mov     r0, r4
        call    paint
        pop     r4
        ret

unlight:
        lda     r0, [lit]
        cmpi    r0, NONE
        beq     ul_out
        movi    r1, NONE
        sta     r1, [lit]
        movi8   r1, 0
        call    paint
ul_out: ret

; ---- the demo: Ode to Joy ----

demo_start:
        movi8   r0, 1
        sta     r0, [demo_on]
        movi8   r0, 0
        sta     r0, [mel_i]
        sta     r0, [bass_i]
        sys     TIME_MS
        sta     r0, [mel_next]
        sta     r0, [bass_next]
        movi8   r0, 0
        movi8   r1, 29
        sys     LOCATE
        movi    r0, 0x000D
        sys     COLOR
        movi    r0, demo_text
        sys     PRINT
        call    hide
        ret

; demo_step: starts every melody and bass note whose time has come.
demo_step:
        push    r4, r5
        sys     TIME_MS
        mov     r4, r0
        lda     r1, [mel_next]
        sub     r0, r1
        bmi     ds_bass         ; not yet
        lda     r5, [mel_i]
        movi    r0, melody
        add     r0, r5
        ldb     r1, [r0+1]      ; eighths
        ldb     r0, [r0]        ; the note; 0 = the end: from the start
        cmpq    r0, 0
        bne     ds_mel
        movi8   r5, 0
        sta     r5, [mel_i]
        movi8   r0, 0
        sta     r0, [bass_i]
        lda     r0, [mel_next]  ; a bar's rest, then again
        addi    r0, 8 * EIGHTH
        sta     r0, [mel_next]
        sta     r0, [bass_next]
        jmp     ds_out
ds_mel: addq    r5, 2
        sta     r5, [mel_i]
        push    r0, r1
        movi    r2, EIGHTH      ; next = next + eighths x EIGHTH
        mul     r2, r1
        lda     r3, [mel_next]
        add     r3, r2
        sta     r3, [mel_next]
        addi    r2, -30         ; a short gap between notes
        call    note_hz
        mov     r1, r0
        movi8   r0, 0
        sys     TONE
        pop     r0, r1
        push    r1
        addi    r0, -LOW_NOTE
        push    r0
        call    light
        pop     r0
        addi    r0, LOW_NOTE
        call    show_note
        pop     r1              ; lit for the note's length: eighths x 10 frames, less 2
        movi8   r0, 10
        mul     r0, r1
        addq    r0, -2
        sta     r0, [lit_t]
ds_bass:
        mov     r0, r4
        lda     r1, [bass_next]
        sub     r0, r1
        bmi     ds_out
        lda     r5, [bass_i]
        movi    r0, bass
        add     r0, r5
        ldb     r1, [r0+1]
        ldb     r0, [r0]
        cmpq    r0, 0
        beq     ds_out          ; the bass waits for the melody to start again
        addq    r5, 2
        sta     r5, [bass_i]
        movi    r2, EIGHTH
        mul     r2, r1
        lda     r3, [bass_next]
        add     r3, r2
        sta     r3, [bass_next]
        addi    r2, -40
        call    note_hz
        mov     r1, r0
        movi8   r0, 1
        sys     TONE
ds_out: pop     r4, r5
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

lit:          .word 0
lit_t:        .word 0
idle_t:       .word 0
demo_on:      .word 0
thereminning: .word 0
old_knob:     .word 0
mel_i:        .word 0
mel_next:     .word 0
bass_i:       .word 0
bass_next:    .word 0

; per note of the octave (C C# D D# E F F# G G# A A# B): black key?, the white key (for a
; black key: the white key on its left)
kinds:      .byte 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0
positions:  .byte 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6
whites:     .byte 0, 2, 4, 5, 7, 9, 11, 12, 14, 16           ; keys 1-9, 0
pentatonic: .byte 0, 2, 4, 7, 9, 12, 14, 16, 19, 21          ; C D E G A, two octaves
names:      .ascii "C C#D D#E F F#G G#A A#B "
; MIDI notes 36 (C2) .. 84 (C6), Hz
hz_table:
        .word   65, 69, 73, 78, 82, 87, 92, 98, 104, 110, 117, 123
        .word   131, 139, 147, 156, 165, 175, 185, 196, 208, 220, 233, 247
        .word   262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494
        .word   523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988
        .word   1047

; Ode to Joy (Beethoven, Symphony No. 9): MIDI note, length in eighths; 0 ends.
C5 = 72
D5 = 74
E5 = 76
F5 = 77
G5 = 79
G4 = 67
melody: .byte E5,2, E5,2, F5,2, G5,2, G5,2, F5,2, E5,2, D5,2
        .byte C5,2, C5,2, D5,2, E5,2, E5,3, D5,1, D5,4
        .byte E5,2, E5,2, F5,2, G5,2, G5,2, F5,2, E5,2, D5,2
        .byte C5,2, C5,2, D5,2, E5,2, D5,3, C5,1, C5,4
        .byte D5,2, D5,2, E5,2, C5,2, D5,2, E5,1, F5,1, E5,2, C5,2
        .byte D5,2, E5,1, F5,1, E5,2, D5,2, C5,2, D5,2, G4,4
        .byte E5,2, E5,2, F5,2, G5,2, G5,2, F5,2, E5,2, D5,2
        .byte C5,2, C5,2, D5,2, E5,2, D5,3, C5,1, C5,4
        .byte 0, 0
; the bass: a note a half bar (C3 = 48, G2 = 43, F2 = 41)
bass:   .byte 48,4, 43,4, 48,4, 43,4, 48,4, 43,4, 43,4, 43,4
        .byte 48,4, 43,4, 48,4, 43,4, 48,4, 43,4, 48,4, 48,4
        .byte 43,4, 48,4, 43,4, 48,4, 43,4, 48,4, 43,4, 43,4
        .byte 48,4, 43,4, 48,4, 43,4, 48,4, 43,4, 48,4, 48,4
        .byte 0, 0

title_text:    .asciz "\n PIANO\n\n"
help_text:     .asciz " 1-9 0: the white keys\n letters: a scale, any letter\n stick: theremin   knob: volume\n Esc: quit"
note_text:     .asciz "NOTE      "
theremin_text: .asciz "THEREMIN  "
hz_text:       .asciz " Hz     "
demo_text:     .asciz " DEMO: Ode to Joy (Beethoven) - play!"
blank_text:    .asciz "                                       "
