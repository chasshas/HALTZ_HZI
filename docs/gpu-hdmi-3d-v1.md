# HALTZ GPU: HDMI output and 3D layer v1 (proposal)

Status: draft, rev 3, 2026-12-08. Steps 1-6 of section 9 are written and pass every PC test, 3D included (hzsim runs CUBE3D); nothing has run on the boards yet. Section 10 lists where each part lives.
Rev 3: the 3D layer (messages, state, compositor slot, rasteriser), the S3 and VM side, the HDMI scanout and test firmware, frame buffers with the TFT mirror, and the GPU's 3D demo. The mesh pool became two fixed pools of 2,048 vertices and 2,048 triangles (also the per-frame limits).
Rev 2: bring-up step 1 firmware: CMake options `HALTZ_GPU_WIRING` (2 default, 1 original) and `HALTZ_GPU_SYS_MHZ` (252 default, 150); flash clock limit; clock report in the banner. Goes with gpu-protocol-v1.md (rev 3) and wiring-v1.md (rev 6), and changes both once it is accepted.
Decided 2026-12-08: the Pico GPU gets an HDMI output (DVI signalling from the RP2350's HSTX block, cable made from a cut HDMI cable and resistors), and a 3D layer is designed together with it, because both need the same change: a frame buffer on the GPU.
This reverses architecture-v1's "no HDMI". The TFT stays and mirrors the picture.

## Design goals
1. The S3, the protocol rules and every existing message stay as they are. A VM program written for v1 runs unchanged and looks the same, only smoother (60 fps instead of about 27).
2. Still "commands, not pixels". 3D scenes are uploaded once (meshes, materials) and then moved with small per-frame messages (camera, objects), never sent as pixels.
3. The panel still changes only at PRESENT. With HDMI this becomes stricter: two frame buffers, swapped at vertical blank, so a frame is never shown half drawn (no tearing).
4. One palette for everything. The frame buffers hold 8-bit palette indices, like the bitmap layer, and are turned into colours while they are sent to the monitor. So palette animation still works, and 3D shading uses palette ramps (the way 8-bit-colour PC games did it).
5. Fits the RP2350's 520 KB with room left, and its speed: one core for drawing, the other for the link and the scanout.
6. The 3D code is portable C like `gpu_state.c` / `gpu_render.c` (no Pico SDK calls), so the PC tests, `hzsim` and a future S3 fallback run the same code.

## 1. Video output
- **DVI over an HDMI plug.** The RP2350's HSTX block sends TMDS (the HDMI/DVI line code) from hardware; no CPU time goes into encoding. Monitors and TVs take DVI on their HDMI inputs. No HDMI audio (sound stays on the I/O board's buzzers).
- **Mode: 640 x 480 at 60 Hz.** The standard lowest mode, accepted by practically every monitor. Every picture pixel is shown 2 x 2, so the picture model stays 320 x 240.
- Timing: 800 x 525 total (16 / 96 / 48 front porch / sync / back porch horizontal, 10 / 2 / 33 vertical), negative syncs. Pixel clock 25.2 MHz (standard: 25.175), 252 Mbit/s per lane, 60.0 Hz.
- **Clock: clk_sys 252 MHz** (PLL: 12 MHz x 126 = 1512 MHz VCO / 6 / 1), **clk_hstx = clk_sys / 2 = 126 MHz**. HSTX sends 2 bits per clock (DDR), so 126 MHz gives the 252 Mbit/s a lane needs.
  - 252 MHz is above the RP2350's rated 150 MHz. Most chips run it at the default core voltage; the firmware sets 1.15 V for margin (inside the range the SDK allows without unlocking). Bring-up check: stress test and 3D demo for an hour.
  - Side effects, all good: the renderer gets 1.68 x faster. With clk_peri = clk_sys the SPI slave limit (clk_peri / 12) goes from 12.5 to 21 MHz, so the 10 MHz link gets headroom. The TFT SPI clock becomes 252 / 6 = 42 MHz (was 37.5; `TFT_SPI_HZ` must change to 42 MHz, because the SDK picks the nearest rate below the one asked for).
  - Bring-up check: SPI and UART at clk_peri = 252 MHz. If they misbehave, clk_peri = 126 MHz (clk_sys / 2); the link must then stay at or below 10 MHz (126 / 12 = 10.5). USB keeps its own 48 MHz PLL.
- **Scanout.** HSTX's TMDS encoder takes RGB565. A DMA channel feeds it from a command list per line: sync and blanking symbols for blank lines, then 640 pixels for visible lines. Each picture line is sent twice (vertical doubling), and each pixel is repeated by HSTX's expander (horizontal doubling: shift 16 bits twice per 32-bit word). If that repeat setting doesn't work on the board, the line expansion below writes 640 pixels instead; it costs 1.3 KB more and a little more time.
- **Palette expansion.** The frame buffers hold palette indices, so each line is turned into RGB565 just before it is sent: core 0, in a DMA interrupt once per picture line (every 63.5 us), looks up 320 indices in the scanout palette and writes them into one of two line buffers. About 1,000 cycles, 4 us; about 6% of core 0. The code and both line buffers live in the scratch RAM banks (SRAM8/9), so the scanout doesn't wait for bus traffic from the drawing core.
- **Scanout palette.** GPU_PALETTE changes the picture state's palette as now; the scanout copy (512 bytes) is updated at the buffer swap, so a palette change appears exactly with its PRESENT.
- **TFT mirror.** The TFT keeps its wiring (on new pins, section 2) and shows the same picture: after each swap, core 1 converts the changed rectangles of the new front buffer to RGB565 strips and DMAs them to the panel, in time left over between frames. If the TFT is still busy at the next swap, the rectangles merge and the TFT skips frames (about 27 fps for full-screen changes, as now). A frame being drawn always wins over the mirror. Console key `m` turns the mirror off and on (on by default).
- **Hot-plug (optional).** HDMI pin 19 (hot-plug detect) is about 5 V when a monitor is connected. Through a 10 k / 20 k divider into GP27 the GPU can report on its console whether a monitor is there. Not needed for anything else; leave it out at first.

## 2. Pins (Pico #1)
HSTX exists only on GP12-GP19, which today carry the TFT's CS/DC/RST and the S3 link. Those move to spare pins. Nothing changes on the S3 side.

| Signal | Now | New | Pico pin |
|---|---|---|---|
| Link SPI0 RX (S3 MOSI) | GP16 | GP4 | 6 |
| Link SPI0 CSn | GP17 | GP5 | 7 |
| Link SPI0 SCK | GP18 | GP6 | 9 |
| Link SPI0 TX (S3 MISO) | GP19 | GP7 | 10 |
| TFT CS | GP13 | GP9 (SPI1 CSn) | 12 |
| TFT DC | GP14 | GP8 | 11 |
| TFT RST | GP15 | GP26 | 31 |
| TFT SCK, MOSI, BL | GP10, GP11, GP22 | unchanged | |
| BUSY, FRAME, RESET (RUN) | GP20, GP21, RUN | unchanged | |
| HDMI D0+ / D0- | - | GP12 / GP13 | 16 / 17 |
| HDMI CLK+ / CLK- | - | GP14 / GP15 | 19 / 20 |
| HDMI D2+ / D2- | - | GP16 / GP17 | 21 / 22 |
| HDMI D1+ / D1- | - | GP18 / GP19 | 24 / 25 |
| HDMI hot-plug (optional) | - | GP27 via divider | 32 |

The HDMI order is the one the Pico DVI Sock and the SDK's HSTX example use. It is not fixed by hardware: each HSTX pin can output any bit, inverted or not, so a pair soldered to other pins, or with + and - swapped, is fixed in `board_pins.h`.
Spare after this: GP2, GP3, GP28 (GP27 if hot-plug is not wired). GP0/GP1 stay the probe UART.

### The HDMI cable
Cut an HDMI cable about 15-20 cm from one plug and use the plug end. Find each wire with a multimeter (continuity from the plug's pins); the colours are not standard. Each data pair is a thin twisted pair with a foil shield and a bare drain wire.

| HDMI pin | Signal | Connect to |
|---|---|---|
| 1 / 3 | D2+ / D2- | 270 ohm -> GP16 / GP17 |
| 4 / 6 | D1+ / D1- | 270 ohm -> GP18 / GP19 |
| 7 / 9 | D0+ / D0- | 270 ohm -> GP12 / GP13 |
| 10 / 12 | CLK+ / CLK- | 270 ohm -> GP14 / GP15 |
| 2, 5, 8, 11 | pair shields (drain wires) | GND (pins 18 and 23 are next to the pairs) |
| 17 | DDC/CEC ground | GND |
| 18 | +5 V | VBUS, pin 40, through a diode if one is at hand (stripe towards HDMI pin 18). Many monitors don't switch on without it |
| 19 | hot-plug detect | not connected, or the optional divider to GP27 |
| 13, 14, 15, 16 | CEC, utility, DDC SCL / SDA | not connected |

- Resistors: 270 ohm is the value used by the Pico DVI Sock as far as known; anything from 220 to 330 ohm should work. The monitor ends each line with 50 ohm to 3.3 V, so the GPIO drives a few mA. Put the resistors at the Pico end.
- Keep each pair twisted up to the Pico, and the untwisted ends under 2-3 cm.
- Ground rule 1 of wiring-v1 (never join 5 V between boards) is not broken: the monitor is not a HALTZ board, and HDMI +5 V is a source-to-monitor supply (at most 55 mA).

## 3. Memory plan (RAM, 520 KB)
Measured today (2026-12-08 build): .data 7.3 KB + .bss 182 KB + heap 2 KB + stacks 8 KB, about 199 KB.

| What | Bytes | Note |
|---|---|---|
| Today's build | about 199 KB | |
| minus RGB565 strip buffers | -20,480 | not needed: drawing goes into the frame buffers |
| Frame buffers, 2 x 320 x 240 x 8 bit | 153,600 | front (scanout) and back (drawing) |
| Scanout line buffers, 2 x 320 x 2 | 1,280 | scratch RAM; 2,560 if HSTX can't repeat pixels |
| Scanout palette | 512 | |
| 3D mesh pools | 49,152 | 2,048 vertices x 10 + 2,048 triangles x 14 |
| 3D tables | about 2 KB | 64 meshes, 64 materials, 64 objects, camera, light |
| 3D transformed vertices, 2048 x 16 | 32,768 | per frame |
| 3D visible triangles, 2048 x 8 | 16,384 | per frame |
| Depth strip, 320 x 16 x 2 | 10,240 | |
| TFT mirror strip, 320 x 8 x 2 | 5,120 | RGB565, one strip at a time |
| Total | about 450 KB | about 70 KB left |

The S3's shadow (`gpu_state_t` in PSRAM) grows by the mesh pool and the 3D tables, from about 119 KB to about 170 KB.

## 4. Drawing and frame timing
- **PRESENT** (unchanged meaning): core 0 stops applying commands and hands the frame to core 1. Core 1 draws the back buffer. When it is done, core 0 goes on applying commands (the picture state is free again) while the finished buffer waits for vertical blank. At vertical blank the buffers swap, the scanout palette is updated, the FRAME pulse goes out and STATUS reports the `present_id`.
- So FRAME now means "this PRESENT is on screen from now on", and frames come at most 60 per second. If drawing takes longer than a frame, the swap waits for the next blank (30 fps, 20 fps, ...): never a half frame. The S3 side doesn't change: it already waits for FRAME before the next PRESENT.
- **Dirty rectangles with two buffers.** The back buffer is two frames old, so it gets redrawn where this frame changed and where the previous frame changed (the union of both cell masks). A frame with nothing changed swaps nothing and only pulses FRAME at the next blank.
- **Compositing** stays per strip (up to 320 x 16), but the output is palette indices written straight into the back buffer. Layers, back to front: backdrop, bitmap, **3D**, tiles, sprites, text, sprites marked ABOVE_TEXT. Index 0 stays transparent in every layer, 3D included (where no triangle is drawn the bitmap or backdrop shows). So a 3D view gets a sky from the bitmap layer and a HUD from tiles, sprites and text.
- **Cursor blink**: drawn into the back buffer and swapped at the next blank (no FRAME pulse), as before.
- **Speed estimates at 252 MHz** (to be measured): the 2D compositor, measured at about 10 ms per full screen at 150 MHz, becomes about 6 ms. 3D vertex work is about 100 cycles per vertex (2,000 vertices: under 1 ms). Filling is about 6-10 cycles per pixel for flat and shaded triangles, about 12-16 textured, with depth test; a full 320 x 240 view with 2 x overdraw takes about 3-5 ms shaded, 6-9 ms textured. Target: about 1,000 triangles filling the screen at 60 fps, 2,000 at 30 fps.
- **Later, if needed**: core 0 is idle while core 1 draws (it applies no commands then), so it can draw every other strip. Not in v1.

## 5. The 3D layer
### Coordinates and units
- Left-handed, y up: x to the right, y up, z forward (into the screen). Integers only on the wire, so the 16-bit VM can drive everything; the GPU turns them into floats.
- Positions: i16 world units. Mesh vertices: i16 model units; an object's scale (u16, 8.8 fixed point: 256 = 1.0) turns model units into world units.
- Angles: u16 binary angles, 65536 = one full turn (16384 = 90 degrees). They wrap for free when a program adds to them.
- Rotation order for objects and the camera: roll (about z), then pitch (about x, positive = nose up), then yaw (about y, positive = turn right). Yaw 0 looks along +z.
- Normals: i8 per axis, 127 = 1.0. They needn't be exactly unit length; the GPU normalises them at load.
- Front faces: corners in clockwise order as seen from the front. Back faces are not drawn unless the material is double-sided.

### What the GPU keeps (picture state, replayed by the S3)
| Item | Count | Content |
|---|---|---|
| Viewport | 1 | rectangle on screen (default: the whole screen); the 3D layer draws and clips only there |
| Camera | 1 | position, yaw, pitch, roll, horizontal field of view (degrees), near and far distance |
| Light | 1 | direction (yaw, pitch), ambient level, diffuse level |
| Materials | 64 | kind, colour ramp or texture, flags |
| Meshes | 64 | vertices (x, y, z, normal) and triangles (3 corners, material, texture coordinates), in two pools shared by all meshes: 2,048 vertices (20 KB) and 2,048 triangles (28 KB) |
| Objects | 64 | mesh, position, rotation, scale, visible |

Pool use: 10 bytes per vertex, 14 per triangle. For example a 300-triangle ship with 160 vertices takes 5.8 KB. The pool sizes are also the per-frame limits, so everything loaded can be on screen at once.

### Materials and shading (all in the 256-colour palette)
- **FLAT**: one shade per triangle from the light. A ramp of `shades` palette entries starting at `colour`, darkest first; light 0-255 picks an entry.
- **SMOOTH** (Gouraud): light per vertex, interpolated across the triangle, with a 4 x 4 ordered dither between neighbouring ramp entries, so 8-16 shades look smooth.
- **TEXTURE**: the texture is made of the existing 16 x 16 4-bit **patterns** (the same ones tiles and sprites use; no new upload message, no new memory). A texture is 1 x 1, 2 x 2 or 4 x 4 patterns (16, 32 or 64 texels square), starting at `pattern`, laid out row by row; texel p gives colour index bank x 16 + p, like sprites. Texel 0 is transparent (cut-outs: fences, leaves; no depth write there). Texture coordinates are u8 per corner and wrap, so a texture repeats across a big triangle. v1 textures are not lit (open question 3). Perspective is corrected every 16 pixels, with straight interpolation in between.
- Flags: DOUBLE_SIDED (no back-face culling), UNLIT (always the brightest ramp entry: lamps, sky, UI in 3D).
- Lighting: light = ambient + diffuse x max(0, N . L), clamped to 255. One directional light.

Default materials after 3D_RESET: all 64 are FLAT on the 24 greys (colour 232, 24 shades). Default palette ramps a program can use at once: the greys, and lines of the 6 x 6 x 6 colour cube; most programs load their own ramps with GPU_PALETTE.

### How a frame is drawn
1. **Prepare (once per frame, core 1):** for each visible object whose bounding sphere is inside the view: build its matrix (float), transform its vertices into camera space, light them (SMOOTH), project them. Cull back faces. Triangles crossing the near plane are clipped against it (one triangle can become two, adding vertices). The rest go into the visible list with their top and bottom screen rows. Limits: 2,048 vertices and 2,048 triangles per frame; anything beyond is not drawn and counted in STATUS.
2. **Per strip (inside the normal compositor):** after the backdrop and bitmap, clear the depth strip, then draw every visible triangle that touches the strip (the list is sorted by top row, so this is a short walk), clipped to the strip and the viewport. Then tiles, sprites and text on top.
3. **Depth:** 16 bits per pixel of near / z (65535 at the near plane, towards 0 far away; it interpolates exactly across a triangle, and is most precise close to the camera). Triangles entirely beyond the far distance are dropped.
4. **Inner loops:** floats for matrices, projection and triangle setup; fixed point for the per-pixel loops. The RP2350's interpolators can step texture addresses. Use `f` constants (`0.5f`): a plain `0.5` makes double-precision maths, which this chip does many times slower.

Anything that changes the 3D state (camera, light, an object, a mesh, a material, the viewport) marks the whole viewport dirty. A 3D scene that doesn't change costs nothing per frame.

## 6. New messages
IDs 0x34-0x3C (free in the GPU range). All S3 -> GPU, no reply, NAK BAD_VALUE / BAD_LEN rules as in gpu-protocol-v1. A NAK with HALTZ_ERR_NO_SPACE (2) means a mesh pool is full.

| ID | Name | LEN | Payload |
|---|---|---|---|
| 0x34 | GPU_3D_RESET | 0 | - |
| 0x35 | GPU_3D_VIEWPORT | 8 | x u16, y u16, w u16, h u16 |
| 0x36 | GPU_3D_CAMERA | 17 | x i16, y i16, z i16, yaw u16, pitch u16, roll u16, fov u8, near u16, far u16 |
| 0x37 | GPU_3D_LIGHT | 6 | yaw u16, pitch u16, ambient u8, diffuse u8 |
| 0x38 | GPU_3D_MATERIAL | 6 | id u8, kind_flags u8, colour u8, shades u8, pattern u8, tex_size u8 |
| 0x39 | GPU_3D_MESH | 5 | id u8, vertices u16, triangles u16 |
| 0x3A | GPU_3D_VERTS | 12-246, 3 + 9n | mesh u8, first u16, n x (x i16, y i16, z i16, nx i8, ny i8, nz i8) |
| 0x3B | GPU_3D_TRIS | 16-250, 3 + 13n | mesh u8, first u16, n x (a u16, b u16, c u16, material u8, ua u8, va u8, ub u8, vb u8, uc u8, vc u8) |
| 0x3C | GPU_3D_OBJECT | 17 | id u8, mesh u8, flags u8, x i16, y i16, z i16, yaw u16, pitch u16, roll u16, scale u16 |

- **GPU_LAYERS**: bit 4 is the new 3D layer (was "must be 0"). Off by default.
- **GPU_INIT** also does GPU_3D_RESET.
- **GPU_3D_RESET**: frees every mesh, hides every object, default materials, viewport = whole screen, camera at (0, 0, 0) looking along +z, fov 90, near 16, far 4096, light from the upper left (yaw 57344 = 45 degrees left, pitch 8192 = 45 degrees up), ambient 64, diffuse 191.
- **GPU_3D_LIGHT**: yaw and pitch point towards the light, with the camera's angle rules (yaw 0, pitch 0 = a light straight ahead along +z). ambient + diffuse above 255 is allowed; light is clamped at 255.
- **GPU_3D_VIEWPORT**: must lie on the screen, w and h at least 8.
- **GPU_3D_CAMERA**: fov 20-160 degrees (horizontal; the vertical one follows from the viewport's shape). 1 <= near < far.
- **GPU_3D_MATERIAL**: id < 64. kind_flags bits 0-1 kind (0 FLAT, 1 SMOOTH, 2 TEXTURE, 3 reserved), bit 6 DOUBLE_SIDED, bit 7 UNLIT, bits 2-5 must be 0. FLAT/SMOOTH: `colour` is the darkest ramp entry, `shades` 1-64 and colour + shades <= 256; `pattern`, `tex_size` must be 0. TEXTURE: `colour` bits 0-3 are the palette bank (bits 4-7 0), `shades` must be 0, `tex_size` 0 / 1 / 2 = 1 x 1 / 2 x 2 / 4 x 4 patterns, the last pattern used must be < 256.
- **GPU_3D_MESH**: id < 64, vertices 1-2048, triangles 1-2048. Reserves room in the pool, contents all 0. Defining an id again reuses its room if the new mesh fits there, otherwise NAK NO_SPACE (GPU_3D_RESET frees everything; programs load all meshes at start).
- **GPU_3D_VERTS / GPU_3D_TRIS**: write entries `first` ... `first + n - 1` of a defined mesh; they must exist. Corners a, b, c < the mesh's vertex count; material < 64. Up to 27 vertices or 19 triangles per message.
- **GPU_3D_OBJECT**: id < 64, mesh < 64. flags bit 7 visible, bits 0-6 must be 0. An object whose mesh isn't defined draws nothing. Higher ids don't draw on top of lower ones; depth decides.
- **GPU_STATUS** grows from 18 to 22 bytes: `tris` u16 (triangles drawn in the last frame) and `tri_drops` u16 (triangles dropped over the per-frame limit, wraps).
- `HALTZ_PROTO_VERSION` 3 -> 4. All three boards need re-flashing (the I/O board only for the version number).

### Sizes on the link (10 MHz)
| Job | Bytes | Time |
|---|---|---|
| Move the camera | 21 | 17 us |
| Move one object | 21 | 17 us |
| Move all 64 objects | 1,344 | 1.1 ms |
| Load a 300-triangle mesh with 160 vertices | about 5.5 KB | 4.4 ms |
| Fill the whole mesh pool | about 46 KB | 37 ms |

A 60 fps game moving its camera and 20 objects uses under 500 bytes of its 20 KB per frame.

## 7. S3 and VM side
- `gpu.c`: one `gpu_3d_*()` call per message, checked with `haltz_gpu_cmd_pack()` like the rest. The shadow is the same `gpu_state_t` with the 3D state added, so replay after a GPU reset includes meshes, materials, objects, camera and light (worst case about 46 KB more, 37 ms at 10 MHz).
- VM system calls with the same numbers (0x34-0x3C). The VM has only six argument registers, so the calls with more fields take the address of a record in VM memory laid out exactly like the message payload: `3D_CAMERA addr`, `3D_OBJECT addr`, `3D_LIGHT addr`, `3D_MATERIAL addr`. `3D_VERTS mesh, first, addr, n` and `3D_TRIS mesh, first, addr, n` read n entries from memory; `3D_MESH id, vertices, triangles`, `3D_VIEWPORT x, y, w, h`, `3D_RESET`. A game keeps its object records in its own memory, changes x, y, z, yaw in place, and calls `3D_OBJECT` with the record's address.
- A small tool, `tools/gen_mesh.py`, turns a Wavefront `.obj` (with material names mapped to material ids) into `.word` / `.byte` tables for `hzasm`, or into C arrays for S3 demos.
- `hzsim` shows the 3D layer automatically, because it uses the GPU's own state and renderer code.
- The bring-up screen gets a 3D demo key (spinning lit objects, a textured floor, a HUD on the text layer) like the `g` scene.

## 8. GPU firmware changes
| File | Change |
|---|---|
| `board_pins.h` | the pin map of section 2 |
| `hdmi.c` (new, Pico only) | clocks and voltage, HSTX setup, scanout DMA and its per-line interrupt, palette expansion, buffer swap at vertical blank, FRAME pulse |
| `gpu_state.c` | 3D state and its messages (portable, shared with the S3 shadow) |
| `gpu_3d.c` (new, portable) | prepare (transform, light, cull, clip, project) and the strip rasteriser |
| `gpu_render.c` | output palette indices into a frame buffer instead of RGB565; call the 3D pass between bitmap and tiles |
| `tft.c` | becomes the mirror (RGB565 conversion of changed rectangles) |
| `main.c` | double-buffer handling, both dirty masks, the new console keys |

Tests (`firmware/gpu-pico/test`, PC):
- The existing fast-versus-reference compositor test continues, now on palette indices.
- A simple reference rasteriser (per pixel, barycentric, double precision) against the fast one on random scenes: they may differ only on triangle edges (a small share of pixels, checked).
- Fixed scenes rendered to PNG: depth order of crossing triangles, back-face culling, near-plane clipping (camera inside a mesh), viewport clipping, texture wrap and transparent texels, the 2,048 limits and the drop counter.
- Message rules: every 3D message's value checks, the pool and NO_SPACE, mesh redefinition.

## 9. Bring-up order
1. **Rewire, same firmware features.** Move the 7 wires (section 2), flash firmware with the new pin map and the 252 MHz clock. The TFT, the link at 10 MHz and the S3 stress test must pass as before.
   Written 2026-12-08, not yet run on the board:
   - `board_pins.h` has both pin maps (`HALTZ_GPU_WIRING`, a CMake option: 2 by default, 1 = the original pins) and the HDMI pins for later. Static checks refuse SPI pins that can't carry their role.
   - The clock comes from the SDK's own runtime init, set by definitions in `CMakeLists.txt` (`HALTZ_GPU_SYS_MHZ`: 252 by default, or 150): PLL 1512 MHz / 6 / 1, clk_peri and clk_hstx = clk_sys, core voltage raised to at least 1.15 V.
   - `clock_setup.c`: the bootrom leaves the flash clock divider as it found it at boot, and the SDK doesn't change it with the system clock. A runtime-init hook that runs just before the clocks go up raises the divider so the flash clock stays at or below 66 MHz (252 / 4 = 63 MHz). The banner shows clk_sys, clk_peri, the core voltage, the flash clock and the divider found at boot, and the pin map.
   - `TFT_SPI_HZ` is now 42 MHz (252 / 6; at 150 MHz the same setting gives 37.5 MHz as before). The backlight PWM divider follows clk_sys (1 kHz at either clock).
   - The 252 MHz clock can be tried before moving any wire: build with `-DHALTZ_GPU_WIRING=1`.
   - Checks on the board: banner shows 252 MHz and 1.15 V; boot screen and `d` demo on the TFT (the demo's fps, `s`, should rise a little: the panel link is faster); S3 bring-up: link at 10 MHz, `t` stress test passes; leave the `d` demo or the S3's `g` scene running for an hour.
2. **Cable check.** Plug in the HDMI cable and a monitor. A console key (`h`) shows colour bars and a 1-pixel grid on HDMI from a test frame buffer.
   Written 2026-12-08 as a separate firmware instead of a console key, not yet run on the board: `src/hdmi.c` (the real scanout, reused in step 3) and `src/hdmi_test.c`, target `haltz_gpu_hdmi_test` (built with wiring 2 and 252 MHz; flash `build/haltz_gpu_hdmi_test.uf2`). Pictures (`p`): colour bars with grey ramp, border and grid; all 256 palette colours; full red, green, blue, white; 1-pixel checks. `a` animates (frame swaps at 60 Hz), `d` / `f` change the pins' drive strength and slew, `s` prints frames, fps, the longest interrupt and how often the HSTX FIFO ran dry.
   Scanout as built: horizontal doubling comes from the line buffer, not from a repeat setting: each word holds the RGB565 pixel in both halves and HSTX shifts 16 bits twice per word (2 line buffers of 320 words, 2.5 KB, plus a 1 KB palette of doubled pixels). The DMA interrupt (DMA_IRQ_1, highest priority) queues each line's command list and pixels on two chained channels and turns the next picture row into its line buffer while the current row's second line is queued. Lane mapping: D0 blue (with the syncs), D1 green, D2 red. If the screen stays black: check +5 V on pin 18 and the clock pair first; wrong colours: swapped data pairs (fix the order in `board_pins.h`); sparkles: wire length, resistors, grounds.
3. **Frame buffers.** The whole 2D picture on HDMI, TFT as mirror. The `d` demo, the S3's `g` demo and the stress test at 60 fps. FRAME pulses at 60 Hz.
   Written (`screen_hdmi.c`, CMake option `HALTZ_GPU_HDMI`, on by default with wiring 2 and 252 MHz): core 1 draws each job's rectangles and the previous job's into the back buffer with `gpu_render_rect_idx`, `hdmi_show` + `hdmi_wait_vblank`, then FRAME. Between jobs it copies changed 8-pixel cell rows of the front buffer to the TFT (`m` turns the mirror off). The scanout interrupt runs on core 0. RAM of the HDMI build with 3D: 456 KB of .bss (TFT-only build: 313 KB).
4. **3D on the GPU alone.** A console key `3` runs a GPU-only 3D demo; it prints prepare and fill times and triangles per frame (checks the estimates of section 4).
   Written (`gpu_scene3d.c`): 16 spinning cubes, 4 smooth balls, a textured floor, a bitmap sky and a text line; 1,152 triangles, about 600 drawn after culling. `s` prints the job time (composing included) and the triangles drawn and dropped. On the PC it renders as designed.
5. **3D from the S3.** Messages, shadow and replay, the bring-up demo key.
   Written: `gpu3d_*()` in `gpu.h` / `gpu_cmds.c`; `gpu_state_check()` against the shadow before sending; the replay rebuilds meshes in allocation order (300 random 3D pictures reproduced; at most 45.5 KB of replay). No bring-up key yet: the VM program covers it.
6. **3D from the VM.** System calls, `gen_mesh.py`, an example program in `tools/vm-examples`.
   Written: G3D_* system calls and SINCOS (vm-v1 rev 3), `tools/gen_mesh.py`, `tools/vm-examples/cube3d.s` (built-in program 4). Runs in hzsim.

## Open questions
1. clk_peri at 252 MHz for SPI and UART, and 252 MHz at 1.15 V: checked at bring-up step 1.
2. Keep the TFT as a mirror for good, or drop it later (frees 5 wires and about 5 KB)?
3. Lit textures: a light table (16 light levels x 256 colours = 4 KB, generated from the palette) would let textures get darker with the light. Later, if wanted.
4. Fog or depth cueing (far triangles fade into the backdrop colour): cheap with palette ramps. Later, if wanted.
5. Is 640 x 480 accepted by the monitor or TV that will be used? Almost all accept it; a few TVs don't. Test at bring-up step 2.
6. Second drawing core (section 4, "later"): only if the measured times need it.

## 10. Where the parts are (2026-12-08)
| Part | Files | Branch |
|---|---|---|
| Contract: IDs, structs, state layout, `gpu_3d.h` | `msg_ids.def`, `gpu.h`, `gpu_msgs.h`, `gpu_state.h`, `gpu_3d.h` | main (48ebda3) |
| Message pack/unpack, 3D state, `gpu_state_check` | `gpu_msgs.c`, `gpu_state.c`, `test_state3d.c` | claude/3d-protocol-state-2e272b |
| Compositor in palette indices, 3D slot | `gpu_render.c/.h`, `test_render.c`, `render_reference.c/.h` | claude/3d-compositor-0a7cd5 |
| Rasteriser | `gpu_3d.c`, `test_3d.c` | claude/3d-rasterizer-871741 |
| S3 driver, replay, VM calls, gen_mesh, CUBE3D | `cpu-s3/src/gpu*.c`, `vm_sys.c`, `vm.c`, `gen_mesh.py`, `cube3d.s` | 3d-s3-vm |
| HDMI scanout, test firmware, frame buffers + mirror, 3D demo | `hdmi.c`, `hdmi_test.c`, `screen_hdmi.c`, `gpu_scene3d.c`, `main.c`, `CMakeLists.txt` | hdmi-test, hdmi-fb (on top of hdmi-test) |

The branches touch different files and merge without conflicts; the S3/VM and HDMI branches need the protocol and compositor branches to build.

Rasteriser as built (gpu_3d.c): prepare once per (state, gen) in float (object matrix yaw x pitch x roll, bounding-sphere cull, camera-space back-face cull, near-plane and guard-band clipping into fans with their own u, v and light, 8-byte records sorted by top row with a counting sort); draw per rectangle with an exact integer edge walk on 1/16-pixel vertices and the top-left rule, attributes from float plane equations stepped in fixed point, 16-bit near/z depth, so any split of the screen into rectangles gives the same pixels. Against a double-precision ray-casting reference on 80 random scenes, 0.043 % of pixels differ, all on edges, intersections or depth ties.
