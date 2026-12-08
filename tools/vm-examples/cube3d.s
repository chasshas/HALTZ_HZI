; CUBE3D: the 3D layer. A cube with three colour ramps spins in front of the camera, a
; smoothly shaded ball circles it, and a checked floor lies below. The stick turns (left and
; right) and walks (up and down); Esc quits. Text stays on top of the 3D picture.
;   build-host/hzrun -t -n 200000 tools/vm-examples/cube3d.hzp        (lists the system calls)
; The mesh tables at the end come from tools/gen_mesh.py (commands next to them).

        .title  "CUBE3D"

LAYERS_TEXT_3D = 0x18           ; TEXT | 3D
KEY_ESCAPE     = 0x29
FLAT           = 0
SMOOTH         = 1
TEXTURE        = 2
VISIBLE        = 0x80
; object record (the GPU_3D_OBJECT payload): id 0, mesh 1, flags 2, x 3, y 5, z 7,
; yaw 9, pitch 11, roll 13, scale 15. Camera record: x 0, y 2, z 4, yaw 6, pitch 8, roll 10,
; fov 12, near 13, far 15.

start:  sys     GFX_INIT
        movi    r0, intro
        sys     PRINT
        movi8   r0, 64          ; colour ramps at 64-127, floor colours at 128-130
        movi    r1, palette
        movi8   r2, 80
        sys     PALETTE
        movi8   r0, 1           ; pattern 1: the floor's checks
        movi    r1, checks
        sys     PATTERN_LOAD
        movi    r4, materials   ; 5 materials of 6 bytes
        movi8   r5, 5
mat:    ldb     r0, [r4]
        ldb     r1, [r4+1]
        ldb     r2, [r4+2]
        ldb     r3, [r4+3]
        push    r4, r5
        ldb     r5, [r4+5]
        ldb     r4, [r4+4]
        sys     G3D_MATERIAL
        pop     r4, r5
        addi    r4, 6
        dbnz    r5, mat
        movi    r4, meshes      ; 3 meshes: id, vertices, triangles, vertex table, triangle table
        movi8   r5, 3
load:   ld      r0, [r4]
        ld      r1, [r4+2]
        ld      r2, [r4+4]
        sys     G3D_MESH
        cmpq    r0, 0
        bne     load_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+6]
        ld      r3, [r4+2]
        sys     G3D_VERTS
        cmpq    r0, 0
        bne     load_fail
        ld      r0, [r4]
        movi8   r1, 0
        ld      r2, [r4+8]
        ld      r3, [r4+4]
        sys     G3D_TRIS
        cmpq    r0, 0
        bne     load_fail
        addi    r4, 10
        dbnz    r5, load
        bra     loaded
load_fail:
        jmp     fail
loaded:
        movi    r0, floor_obj   ; the floor never moves: once is enough
        sys     G3D_OBJECT
        movi8   r0, LAYERS_TEXT_3D
        sys     LAYERS

frame:  lda     r0, [cube_obj+9]  ; the cube spins about two axes
        addi    r0, 400
        sta     r0, [cube_obj+9]
        lda     r0, [cube_obj+11]
        addi    r0, 170
        sta     r0, [cube_obj+11]

        lda     r0, [ball_angle]  ; the ball circles the cube, radius 128
        addi    r0, 450
        sta     r0, [ball_angle]
        sys     SINCOS          ; r0 = 16384 sin, r1 = 16384 cos
        sarq    r0, 7
        sarq    r1, 7
        addi    r0, 300         ; the cube is at z = 300
        sta     r0, [ball_obj+7]
        sta     r1, [ball_obj+3]

        sys     STICK           ; r0 x, r1 y: -1000..1000
        sarq    r0, 1           ; turn up to 500 / 65536 of a turn per frame
        lda     r4, [camera+6]
        add     r4, r0
        sta     r4, [camera+6]
        mov     r5, r1
        sarq    r5, 6           ; walking speed -16..15
        mov     r0, r4
        sys     SINCOS          ; heading: x += sin, z += cos
        sarq    r0, 10
        sarq    r1, 10
        mul     r0, r5
        mul     r1, r5
        sarq    r0, 3
        sarq    r1, 3
        lda     r2, [camera]
        add     r2, r0
        sta     r2, [camera]
        lda     r2, [camera+4]
        add     r2, r1
        sta     r2, [camera+4]

        movi    r0, camera
        sys     G3D_CAMERA
        movi    r0, cube_obj
        sys     G3D_OBJECT
        movi    r0, ball_obj
        sys     G3D_OBJECT

keys:   sys     KEY_GET         ; r1 = usage, 0 = no key
        cmpq    r1, 0
        beq     show
        cmpi8   r1, KEY_ESCAPE
        beq     quit
        bra     keys
show:   sys     FRAME
        jmp     frame

fail:   push    r0
        movi    r0, failed
        sys     PRINT
        pop     r0
        mov     r1, r0
        movi8   r0, 0
        sys     PRINT_NUM
quit:   movi8   r0, 0
        sys     EXIT

intro:  .asciz  "CUBE3D   stick: turn / walk   Esc: quit\n"
failed: .asciz  "\nmesh refused, error "
ball_angle: .word 0

camera:    .word   0, 40, -60       ; x, y, z
           .word   0, -1200, 0      ; yaw, pitch (a little down), roll
           .byte   90               ; fov
           .word   16, 3000         ; near, far
cube_obj:  .byte   0, 0, VISIBLE
           .word   0, 0, 300, 0, 0, 0, 256
ball_obj:  .byte   1, 1, VISIBLE
           .word   0, 0, 300, 0, 0, 0, 256
floor_obj: .byte   2, 2, VISIBLE
           .word   0, -50, 300, 0, 0, 0, 256

; id, kind_flags, colour, shades, pattern, tex_size
materials: .byte   0, FLAT, 64, 16, 0, 0        ; cube x faces: red
           .byte   1, FLAT, 80, 16, 0, 0        ; cube y faces: green
           .byte   2, FLAT, 96, 16, 0, 0        ; cube z faces: blue
           .byte   3, SMOOTH, 112, 16, 0, 0     ; ball: yellow
           .byte   4, TEXTURE, 8, 0, 1, 0       ; floor: pattern 1, palette bank 8 (128-143)

meshes:    .word   0, cube_nv, cube_nt, cube_verts, cube_tris
           .word   1, ball_nv, ball_nt, ball_verts, ball_tris
           .word   2, floor_nv, floor_nt, floor_verts, floor_tris

; 64-79 red, 80-95 green, 96-111 blue, 112-127 yellow (dark to bright), 129-130 floor
palette:
        .word   0x1820, 0x2840, 0x3861, 0x4881, 0x58A1, 0x68C2, 0x78E2, 0x8102
        .word   0x9103, 0xA123, 0xB143, 0xC163, 0xD184, 0xE1A4, 0xF1C4, 0xF9E5
        .word   0x00C1, 0x0921, 0x09A2, 0x1203, 0x1263, 0x1AC4, 0x1B44, 0x23A5
        .word   0x2405, 0x2466, 0x2CC7, 0x2D47, 0x35A8, 0x3608, 0x3E69, 0x3EEA
        .word   0x0063, 0x08A5, 0x08E7, 0x1129, 0x114B, 0x198D, 0x19CF, 0x2210
        .word   0x2232, 0x2274, 0x2AB6, 0x2AF8, 0x331A, 0x335C, 0x3B9E, 0x3BDF
        .word   0x18C0, 0x2921, 0x39A1, 0x4A02, 0x5A62, 0x6AC3, 0x7B43, 0x83A4
        .word   0x9404, 0xA464, 0xB4C5, 0xC545, 0xD5A6, 0xE606, 0xF667, 0xFEE7
        .word   0x0000, 0x2A26, 0x95F1, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000

; 16 x 16, 4 bits a pixel: 8 x 8 checks of colour 1 and 2 (bank 8: indices 129, 130)
checks:
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11
        .byte   0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11

; python3 tools/gen_mesh.py --cube 40 --label cube
; cube: generated by tools/gen_mesh.py from --cube 40
; 24 vertices (x, y, z, nx, ny, nz), 12 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
cube_nv = 24
cube_nt = 12
cube_verts:
        .word   40, -40, 40
        .byte   127, 0, 0
        .word   40, 40, -40
        .byte   127, 0, 0
        .word   40, 40, 40
        .byte   127, 0, 0
        .word   40, -40, -40
        .byte   127, 0, 0
        .word   -40, -40, -40
        .byte   -127, 0, 0
        .word   -40, 40, 40
        .byte   -127, 0, 0
        .word   -40, 40, -40
        .byte   -127, 0, 0
        .word   -40, -40, 40
        .byte   -127, 0, 0
        .word   -40, 40, 40
        .byte   0, 127, 0
        .word   40, 40, -40
        .byte   0, 127, 0
        .word   -40, 40, -40
        .byte   0, 127, 0
        .word   40, 40, 40
        .byte   0, 127, 0
        .word   -40, -40, -40
        .byte   0, -127, 0
        .word   40, -40, 40
        .byte   0, -127, 0
        .word   -40, -40, 40
        .byte   0, -127, 0
        .word   40, -40, -40
        .byte   0, -127, 0
        .word   -40, -40, -40
        .byte   0, 0, -127
        .word   40, 40, -40
        .byte   0, 0, -127
        .word   40, -40, -40
        .byte   0, 0, -127
        .word   -40, 40, -40
        .byte   0, 0, -127
        .word   40, -40, 40
        .byte   0, 0, 127
        .word   -40, 40, 40
        .byte   0, 0, 127
        .word   -40, -40, 40
        .byte   0, 0, 127
        .word   40, 40, 40
        .byte   0, 0, 127
cube_tris:
        .word   0, 1, 2
        .byte   0, 0, 16, 16, 0, 16, 16
        .word   0, 3, 1
        .byte   0, 0, 16, 0, 0, 16, 0
        .word   4, 5, 6
        .byte   0, 0, 16, 16, 0, 16, 16
        .word   4, 7, 5
        .byte   0, 0, 16, 0, 0, 16, 0
        .word   8, 9, 10
        .byte   1, 0, 16, 16, 0, 16, 16
        .word   8, 11, 9
        .byte   1, 0, 16, 0, 0, 16, 0
        .word   12, 13, 14
        .byte   1, 0, 16, 16, 0, 16, 16
        .word   12, 15, 13
        .byte   1, 0, 16, 0, 0, 16, 0
        .word   16, 17, 18
        .byte   2, 0, 16, 16, 0, 16, 16
        .word   16, 19, 17
        .byte   2, 0, 16, 0, 0, 16, 0
        .word   20, 21, 22
        .byte   2, 0, 16, 16, 0, 16, 16
        .word   20, 23, 21
        .byte   2, 0, 16, 0, 0, 16, 0

; python3 tools/gen_mesh.py --sphere 24 --rings 6 --segments 10 --default-material 3 --label ball
; ball: generated by tools/gen_mesh.py from --sphere 24 --rings 6 --segments 10
; 52 vertices (x, y, z, nx, ny, nz), 100 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
ball_nv = 52
ball_nt = 100
ball_verts:
        .word   0, 24, 0
        .byte   0, 127, 0
        .word   12, 21, 0
        .byte   64, 110, 0
        .word   10, 21, -7
        .byte   51, 110, -37
        .word   4, 21, -11
        .byte   20, 110, -60
        .word   -4, 21, -11
        .byte   -20, 110, -60
        .word   -10, 21, -7
        .byte   -51, 110, -37
        .word   -12, 21, 0
        .byte   -64, 110, 0
        .word   -10, 21, 7
        .byte   -51, 110, 37
        .word   -4, 21, 11
        .byte   -20, 110, 60
        .word   4, 21, 11
        .byte   20, 110, 60
        .word   10, 21, 7
        .byte   51, 110, 37
        .word   17, 12, -12
        .byte   89, 64, -65
        .word   21, 12, 0
        .byte   110, 64, 0
        .word   6, 12, -20
        .byte   34, 64, -105
        .word   -6, 12, -20
        .byte   -34, 64, -105
        .word   -17, 12, -12
        .byte   -89, 64, -65
        .word   -21, 12, 0
        .byte   -110, 64, 0
        .word   -17, 12, 12
        .byte   -89, 64, 65
        .word   -6, 12, 20
        .byte   -34, 64, 105
        .word   6, 12, 20
        .byte   34, 64, 105
        .word   17, 12, 12
        .byte   89, 64, 65
        .word   19, 0, -14
        .byte   103, 0, -75
        .word   24, 0, 0
        .byte   127, 0, 0
        .word   7, 0, -23
        .byte   39, 0, -121
        .word   -7, 0, -23
        .byte   -39, 0, -121
        .word   -19, 0, -14
        .byte   -103, 0, -75
        .word   -24, 0, 0
        .byte   -127, 0, 0
        .word   -19, 0, 14
        .byte   -103, 0, 75
        .word   -7, 0, 23
        .byte   -39, 0, 121
        .word   7, 0, 23
        .byte   39, 0, 121
        .word   19, 0, 14
        .byte   103, 0, 75
        .word   17, -12, -12
        .byte   89, -64, -65
        .word   21, -12, 0
        .byte   110, -64, 0
        .word   6, -12, -20
        .byte   34, -64, -105
        .word   -6, -12, -20
        .byte   -34, -64, -105
        .word   -17, -12, -12
        .byte   -89, -64, -65
        .word   -21, -12, 0
        .byte   -110, -64, 0
        .word   -17, -12, 12
        .byte   -89, -64, 65
        .word   -6, -12, 20
        .byte   -34, -64, 105
        .word   6, -12, 20
        .byte   34, -64, 105
        .word   17, -12, 12
        .byte   89, -64, 65
        .word   10, -21, -7
        .byte   51, -110, -37
        .word   12, -21, 0
        .byte   64, -110, 0
        .word   4, -21, -11
        .byte   20, -110, -60
        .word   -4, -21, -11
        .byte   -20, -110, -60
        .word   -10, -21, -7
        .byte   -51, -110, -37
        .word   -12, -21, 0
        .byte   -64, -110, 0
        .word   -10, -21, 7
        .byte   -51, -110, 37
        .word   -4, -21, 11
        .byte   -20, -110, 60
        .word   4, -21, 11
        .byte   20, -110, 60
        .word   10, -21, 7
        .byte   51, -110, 37
        .word   0, -24, 0
        .byte   0, -127, 0
ball_tris:
        .word   0, 1, 2
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 2, 3
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 3, 4
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 4, 5
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 5, 6
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 6, 7
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 7, 8
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 8, 9
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 9, 10
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   0, 10, 1
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   1, 11, 2
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   1, 12, 11
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   2, 13, 3
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   2, 11, 13
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   3, 14, 4
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   3, 13, 14
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   4, 15, 5
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   4, 14, 15
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   5, 16, 6
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   5, 15, 16
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   6, 17, 7
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   6, 16, 17
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   7, 18, 8
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   7, 17, 18
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   8, 19, 9
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   8, 18, 19
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   9, 20, 10
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   9, 19, 20
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   10, 12, 1
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   10, 20, 12
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   12, 21, 11
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   12, 22, 21
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   11, 23, 13
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   11, 21, 23
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   13, 24, 14
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   13, 23, 24
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   14, 25, 15
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   14, 24, 25
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   15, 26, 16
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   15, 25, 26
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   16, 27, 17
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   16, 26, 27
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   17, 28, 18
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   17, 27, 28
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   18, 29, 19
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   18, 28, 29
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   19, 30, 20
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   19, 29, 30
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   20, 22, 12
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   20, 30, 22
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   22, 31, 21
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   22, 32, 31
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   21, 33, 23
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   21, 31, 33
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   23, 34, 24
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   23, 33, 34
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   24, 35, 25
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   24, 34, 35
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   25, 36, 26
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   25, 35, 36
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   26, 37, 27
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   26, 36, 37
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   27, 38, 28
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   27, 37, 38
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   28, 39, 29
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   28, 38, 39
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   29, 40, 30
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   29, 39, 40
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   30, 32, 22
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   30, 40, 32
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   32, 41, 31
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   32, 42, 41
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   31, 43, 33
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   31, 41, 43
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   33, 44, 34
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   33, 43, 44
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   34, 45, 35
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   34, 44, 45
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   35, 46, 36
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   35, 45, 46
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   36, 47, 37
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   36, 46, 47
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   37, 48, 38
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   37, 47, 48
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   38, 49, 39
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   38, 48, 49
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   39, 50, 40
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   39, 49, 50
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   40, 42, 32
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   40, 50, 42
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   42, 51, 41
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   41, 51, 43
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   43, 51, 44
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   44, 51, 45
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   45, 51, 46
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   46, 51, 47
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   47, 51, 48
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   48, 51, 49
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   49, 51, 50
        .byte   3, 0, 0, 0, 0, 0, 0
        .word   50, 51, 42
        .byte   3, 0, 0, 0, 0, 0, 0

; python3 tools/gen_mesh.py --plane 400 --tiles 8 --tex 16 --default-material 4 --label floor
; floor: generated by tools/gen_mesh.py from --plane 400 --tiles 8 --tex 16
; 81 vertices (x, y, z, nx, ny, nz), 128 triangles (a, b, c, material, ua, va, ub, vb, uc, vc)
floor_nv = 81
floor_nt = 128
floor_verts:
        .word   -400, 0, 400
        .byte   0, 127, 0
        .word   -300, 0, 300
        .byte   0, 127, 0
        .word   -400, 0, 300
        .byte   0, 127, 0
        .word   -300, 0, 400
        .byte   0, 127, 0
        .word   -200, 0, 300
        .byte   0, 127, 0
        .word   -200, 0, 400
        .byte   0, 127, 0
        .word   -100, 0, 300
        .byte   0, 127, 0
        .word   -100, 0, 400
        .byte   0, 127, 0
        .word   0, 0, 300
        .byte   0, 127, 0
        .word   0, 0, 400
        .byte   0, 127, 0
        .word   100, 0, 300
        .byte   0, 127, 0
        .word   100, 0, 400
        .byte   0, 127, 0
        .word   200, 0, 300
        .byte   0, 127, 0
        .word   200, 0, 400
        .byte   0, 127, 0
        .word   300, 0, 300
        .byte   0, 127, 0
        .word   300, 0, 400
        .byte   0, 127, 0
        .word   400, 0, 300
        .byte   0, 127, 0
        .word   400, 0, 400
        .byte   0, 127, 0
        .word   -300, 0, 200
        .byte   0, 127, 0
        .word   -400, 0, 200
        .byte   0, 127, 0
        .word   -200, 0, 200
        .byte   0, 127, 0
        .word   -100, 0, 200
        .byte   0, 127, 0
        .word   0, 0, 200
        .byte   0, 127, 0
        .word   100, 0, 200
        .byte   0, 127, 0
        .word   200, 0, 200
        .byte   0, 127, 0
        .word   300, 0, 200
        .byte   0, 127, 0
        .word   400, 0, 200
        .byte   0, 127, 0
        .word   -300, 0, 100
        .byte   0, 127, 0
        .word   -400, 0, 100
        .byte   0, 127, 0
        .word   -200, 0, 100
        .byte   0, 127, 0
        .word   -100, 0, 100
        .byte   0, 127, 0
        .word   0, 0, 100
        .byte   0, 127, 0
        .word   100, 0, 100
        .byte   0, 127, 0
        .word   200, 0, 100
        .byte   0, 127, 0
        .word   300, 0, 100
        .byte   0, 127, 0
        .word   400, 0, 100
        .byte   0, 127, 0
        .word   -300, 0, 0
        .byte   0, 127, 0
        .word   -400, 0, 0
        .byte   0, 127, 0
        .word   -200, 0, 0
        .byte   0, 127, 0
        .word   -100, 0, 0
        .byte   0, 127, 0
        .word   0, 0, 0
        .byte   0, 127, 0
        .word   100, 0, 0
        .byte   0, 127, 0
        .word   200, 0, 0
        .byte   0, 127, 0
        .word   300, 0, 0
        .byte   0, 127, 0
        .word   400, 0, 0
        .byte   0, 127, 0
        .word   -300, 0, -100
        .byte   0, 127, 0
        .word   -400, 0, -100
        .byte   0, 127, 0
        .word   -200, 0, -100
        .byte   0, 127, 0
        .word   -100, 0, -100
        .byte   0, 127, 0
        .word   0, 0, -100
        .byte   0, 127, 0
        .word   100, 0, -100
        .byte   0, 127, 0
        .word   200, 0, -100
        .byte   0, 127, 0
        .word   300, 0, -100
        .byte   0, 127, 0
        .word   400, 0, -100
        .byte   0, 127, 0
        .word   -300, 0, -200
        .byte   0, 127, 0
        .word   -400, 0, -200
        .byte   0, 127, 0
        .word   -200, 0, -200
        .byte   0, 127, 0
        .word   -100, 0, -200
        .byte   0, 127, 0
        .word   0, 0, -200
        .byte   0, 127, 0
        .word   100, 0, -200
        .byte   0, 127, 0
        .word   200, 0, -200
        .byte   0, 127, 0
        .word   300, 0, -200
        .byte   0, 127, 0
        .word   400, 0, -200
        .byte   0, 127, 0
        .word   -300, 0, -300
        .byte   0, 127, 0
        .word   -400, 0, -300
        .byte   0, 127, 0
        .word   -200, 0, -300
        .byte   0, 127, 0
        .word   -100, 0, -300
        .byte   0, 127, 0
        .word   0, 0, -300
        .byte   0, 127, 0
        .word   100, 0, -300
        .byte   0, 127, 0
        .word   200, 0, -300
        .byte   0, 127, 0
        .word   300, 0, -300
        .byte   0, 127, 0
        .word   400, 0, -300
        .byte   0, 127, 0
        .word   -300, 0, -400
        .byte   0, 127, 0
        .word   -400, 0, -400
        .byte   0, 127, 0
        .word   -200, 0, -400
        .byte   0, 127, 0
        .word   -100, 0, -400
        .byte   0, 127, 0
        .word   0, 0, -400
        .byte   0, 127, 0
        .word   100, 0, -400
        .byte   0, 127, 0
        .word   200, 0, -400
        .byte   0, 127, 0
        .word   300, 0, -400
        .byte   0, 127, 0
        .word   400, 0, -400
        .byte   0, 127, 0
floor_tris:
        .word   0, 1, 2
        .byte   4, 0, 16, 16, 0, 0, 0
        .word   0, 3, 1
        .byte   4, 0, 16, 16, 16, 16, 0
        .word   3, 4, 1
        .byte   4, 16, 16, 32, 0, 16, 0
        .word   3, 5, 4
        .byte   4, 16, 16, 32, 16, 32, 0
        .word   5, 6, 4
        .byte   4, 32, 16, 48, 0, 32, 0
        .word   5, 7, 6
        .byte   4, 32, 16, 48, 16, 48, 0
        .word   7, 8, 6
        .byte   4, 48, 16, 64, 0, 48, 0
        .word   7, 9, 8
        .byte   4, 48, 16, 64, 16, 64, 0
        .word   9, 10, 8
        .byte   4, 64, 16, 80, 0, 64, 0
        .word   9, 11, 10
        .byte   4, 64, 16, 80, 16, 80, 0
        .word   11, 12, 10
        .byte   4, 80, 16, 96, 0, 80, 0
        .word   11, 13, 12
        .byte   4, 80, 16, 96, 16, 96, 0
        .word   13, 14, 12
        .byte   4, 96, 16, 112, 0, 96, 0
        .word   13, 15, 14
        .byte   4, 96, 16, 112, 16, 112, 0
        .word   15, 16, 14
        .byte   4, 112, 16, 128, 0, 112, 0
        .word   15, 17, 16
        .byte   4, 112, 16, 128, 16, 128, 0
        .word   2, 18, 19
        .byte   4, 0, 0, 16, 240, 0, 240
        .word   2, 1, 18
        .byte   4, 0, 0, 16, 0, 16, 240
        .word   1, 20, 18
        .byte   4, 16, 0, 32, 240, 16, 240
        .word   1, 4, 20
        .byte   4, 16, 0, 32, 0, 32, 240
        .word   4, 21, 20
        .byte   4, 32, 0, 48, 240, 32, 240
        .word   4, 6, 21
        .byte   4, 32, 0, 48, 0, 48, 240
        .word   6, 22, 21
        .byte   4, 48, 0, 64, 240, 48, 240
        .word   6, 8, 22
        .byte   4, 48, 0, 64, 0, 64, 240
        .word   8, 23, 22
        .byte   4, 64, 0, 80, 240, 64, 240
        .word   8, 10, 23
        .byte   4, 64, 0, 80, 0, 80, 240
        .word   10, 24, 23
        .byte   4, 80, 0, 96, 240, 80, 240
        .word   10, 12, 24
        .byte   4, 80, 0, 96, 0, 96, 240
        .word   12, 25, 24
        .byte   4, 96, 0, 112, 240, 96, 240
        .word   12, 14, 25
        .byte   4, 96, 0, 112, 0, 112, 240
        .word   14, 26, 25
        .byte   4, 112, 0, 128, 240, 112, 240
        .word   14, 16, 26
        .byte   4, 112, 0, 128, 0, 128, 240
        .word   19, 27, 28
        .byte   4, 0, 240, 16, 224, 0, 224
        .word   19, 18, 27
        .byte   4, 0, 240, 16, 240, 16, 224
        .word   18, 29, 27
        .byte   4, 16, 240, 32, 224, 16, 224
        .word   18, 20, 29
        .byte   4, 16, 240, 32, 240, 32, 224
        .word   20, 30, 29
        .byte   4, 32, 240, 48, 224, 32, 224
        .word   20, 21, 30
        .byte   4, 32, 240, 48, 240, 48, 224
        .word   21, 31, 30
        .byte   4, 48, 240, 64, 224, 48, 224
        .word   21, 22, 31
        .byte   4, 48, 240, 64, 240, 64, 224
        .word   22, 32, 31
        .byte   4, 64, 240, 80, 224, 64, 224
        .word   22, 23, 32
        .byte   4, 64, 240, 80, 240, 80, 224
        .word   23, 33, 32
        .byte   4, 80, 240, 96, 224, 80, 224
        .word   23, 24, 33
        .byte   4, 80, 240, 96, 240, 96, 224
        .word   24, 34, 33
        .byte   4, 96, 240, 112, 224, 96, 224
        .word   24, 25, 34
        .byte   4, 96, 240, 112, 240, 112, 224
        .word   25, 35, 34
        .byte   4, 112, 240, 128, 224, 112, 224
        .word   25, 26, 35
        .byte   4, 112, 240, 128, 240, 128, 224
        .word   28, 36, 37
        .byte   4, 0, 224, 16, 208, 0, 208
        .word   28, 27, 36
        .byte   4, 0, 224, 16, 224, 16, 208
        .word   27, 38, 36
        .byte   4, 16, 224, 32, 208, 16, 208
        .word   27, 29, 38
        .byte   4, 16, 224, 32, 224, 32, 208
        .word   29, 39, 38
        .byte   4, 32, 224, 48, 208, 32, 208
        .word   29, 30, 39
        .byte   4, 32, 224, 48, 224, 48, 208
        .word   30, 40, 39
        .byte   4, 48, 224, 64, 208, 48, 208
        .word   30, 31, 40
        .byte   4, 48, 224, 64, 224, 64, 208
        .word   31, 41, 40
        .byte   4, 64, 224, 80, 208, 64, 208
        .word   31, 32, 41
        .byte   4, 64, 224, 80, 224, 80, 208
        .word   32, 42, 41
        .byte   4, 80, 224, 96, 208, 80, 208
        .word   32, 33, 42
        .byte   4, 80, 224, 96, 224, 96, 208
        .word   33, 43, 42
        .byte   4, 96, 224, 112, 208, 96, 208
        .word   33, 34, 43
        .byte   4, 96, 224, 112, 224, 112, 208
        .word   34, 44, 43
        .byte   4, 112, 224, 128, 208, 112, 208
        .word   34, 35, 44
        .byte   4, 112, 224, 128, 224, 128, 208
        .word   37, 45, 46
        .byte   4, 0, 208, 16, 192, 0, 192
        .word   37, 36, 45
        .byte   4, 0, 208, 16, 208, 16, 192
        .word   36, 47, 45
        .byte   4, 16, 208, 32, 192, 16, 192
        .word   36, 38, 47
        .byte   4, 16, 208, 32, 208, 32, 192
        .word   38, 48, 47
        .byte   4, 32, 208, 48, 192, 32, 192
        .word   38, 39, 48
        .byte   4, 32, 208, 48, 208, 48, 192
        .word   39, 49, 48
        .byte   4, 48, 208, 64, 192, 48, 192
        .word   39, 40, 49
        .byte   4, 48, 208, 64, 208, 64, 192
        .word   40, 50, 49
        .byte   4, 64, 208, 80, 192, 64, 192
        .word   40, 41, 50
        .byte   4, 64, 208, 80, 208, 80, 192
        .word   41, 51, 50
        .byte   4, 80, 208, 96, 192, 80, 192
        .word   41, 42, 51
        .byte   4, 80, 208, 96, 208, 96, 192
        .word   42, 52, 51
        .byte   4, 96, 208, 112, 192, 96, 192
        .word   42, 43, 52
        .byte   4, 96, 208, 112, 208, 112, 192
        .word   43, 53, 52
        .byte   4, 112, 208, 128, 192, 112, 192
        .word   43, 44, 53
        .byte   4, 112, 208, 128, 208, 128, 192
        .word   46, 54, 55
        .byte   4, 0, 192, 16, 176, 0, 176
        .word   46, 45, 54
        .byte   4, 0, 192, 16, 192, 16, 176
        .word   45, 56, 54
        .byte   4, 16, 192, 32, 176, 16, 176
        .word   45, 47, 56
        .byte   4, 16, 192, 32, 192, 32, 176
        .word   47, 57, 56
        .byte   4, 32, 192, 48, 176, 32, 176
        .word   47, 48, 57
        .byte   4, 32, 192, 48, 192, 48, 176
        .word   48, 58, 57
        .byte   4, 48, 192, 64, 176, 48, 176
        .word   48, 49, 58
        .byte   4, 48, 192, 64, 192, 64, 176
        .word   49, 59, 58
        .byte   4, 64, 192, 80, 176, 64, 176
        .word   49, 50, 59
        .byte   4, 64, 192, 80, 192, 80, 176
        .word   50, 60, 59
        .byte   4, 80, 192, 96, 176, 80, 176
        .word   50, 51, 60
        .byte   4, 80, 192, 96, 192, 96, 176
        .word   51, 61, 60
        .byte   4, 96, 192, 112, 176, 96, 176
        .word   51, 52, 61
        .byte   4, 96, 192, 112, 192, 112, 176
        .word   52, 62, 61
        .byte   4, 112, 192, 128, 176, 112, 176
        .word   52, 53, 62
        .byte   4, 112, 192, 128, 192, 128, 176
        .word   55, 63, 64
        .byte   4, 0, 176, 16, 160, 0, 160
        .word   55, 54, 63
        .byte   4, 0, 176, 16, 176, 16, 160
        .word   54, 65, 63
        .byte   4, 16, 176, 32, 160, 16, 160
        .word   54, 56, 65
        .byte   4, 16, 176, 32, 176, 32, 160
        .word   56, 66, 65
        .byte   4, 32, 176, 48, 160, 32, 160
        .word   56, 57, 66
        .byte   4, 32, 176, 48, 176, 48, 160
        .word   57, 67, 66
        .byte   4, 48, 176, 64, 160, 48, 160
        .word   57, 58, 67
        .byte   4, 48, 176, 64, 176, 64, 160
        .word   58, 68, 67
        .byte   4, 64, 176, 80, 160, 64, 160
        .word   58, 59, 68
        .byte   4, 64, 176, 80, 176, 80, 160
        .word   59, 69, 68
        .byte   4, 80, 176, 96, 160, 80, 160
        .word   59, 60, 69
        .byte   4, 80, 176, 96, 176, 96, 160
        .word   60, 70, 69
        .byte   4, 96, 176, 112, 160, 96, 160
        .word   60, 61, 70
        .byte   4, 96, 176, 112, 176, 112, 160
        .word   61, 71, 70
        .byte   4, 112, 176, 128, 160, 112, 160
        .word   61, 62, 71
        .byte   4, 112, 176, 128, 176, 128, 160
        .word   64, 72, 73
        .byte   4, 0, 160, 16, 144, 0, 144
        .word   64, 63, 72
        .byte   4, 0, 160, 16, 160, 16, 144
        .word   63, 74, 72
        .byte   4, 16, 160, 32, 144, 16, 144
        .word   63, 65, 74
        .byte   4, 16, 160, 32, 160, 32, 144
        .word   65, 75, 74
        .byte   4, 32, 160, 48, 144, 32, 144
        .word   65, 66, 75
        .byte   4, 32, 160, 48, 160, 48, 144
        .word   66, 76, 75
        .byte   4, 48, 160, 64, 144, 48, 144
        .word   66, 67, 76
        .byte   4, 48, 160, 64, 160, 64, 144
        .word   67, 77, 76
        .byte   4, 64, 160, 80, 144, 64, 144
        .word   67, 68, 77
        .byte   4, 64, 160, 80, 160, 80, 144
        .word   68, 78, 77
        .byte   4, 80, 160, 96, 144, 80, 144
        .word   68, 69, 78
        .byte   4, 80, 160, 96, 160, 96, 144
        .word   69, 79, 78
        .byte   4, 96, 160, 112, 144, 96, 144
        .word   69, 70, 79
        .byte   4, 96, 160, 112, 160, 112, 144
        .word   70, 80, 79
        .byte   4, 112, 160, 128, 144, 112, 144
        .word   70, 71, 80
        .byte   4, 112, 160, 128, 160, 128, 144
