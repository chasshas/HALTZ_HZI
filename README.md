# HALTZ

HALTZ is a hobby homebrew computer built from several dev boards that talk to each other over
wires. An ESP32-S3 runs the kernel and the HALTZ virtual machine. A Raspberry Pi Pico 2 W drives
the display, and a classic ESP32 handles input, sound and the status LED. All boards speak one
small framed protocol (`shared/haltz_proto`).

## Boards

| Board | Role | Project folder |
|---|---|---|
| ESP32-S3-DevKitC-1, ESP32-S3-WROOM-1 N16R8 (16 MB quad flash, 8 MB octal PSRAM) | CPU: kernel + HALTZ virtual machine | `firmware/cpu-s3` |
| ESP32 DevKit V1 (ESP32-WROOM-32, 30-pin) | I/O: Bluetooth keyboard (Bluepad32), thumbstick, knob, 2 buzzers, RGB LED | `firmware/io-esp32` |
| Raspberry Pi Pico 2 W #1 (RP2350) | GPU: drives a 240x320 ST7789V TFT | `firmware/gpu-pico` |
| Raspberry Pi Pico 2 W #2 | Debug probe (official debugprobe UF2) | none |

Links: S3 SPI host A (master) to Pico #1 SPI0 (slave) for GPU commands. S3 UART1 to ESP32
UART2 for input events, sound and LED. S3 SPI host B to an RC522 card reader. Pins are in each
project's `board_pins.h`.

## Repo layout

```
haltz.code-workspace   VS Code multi-root workspace
shared/haltz_proto/    C11 shared library (frames, CRC-8, messages, the HALTZ VM, program images) + PC tests
firmware/cpu-s3/       PlatformIO, ESP-IDF, C
firmware/io-esp32/     PlatformIO, ESP-IDF + Arduino + Bluepad32, C++ (from the Bluepad32 template)
firmware/gpu-pico/     Pico SDK 2.x, C
firmware/kbd-pico/     Pico SDK 2.x, C: the HZI+ matrix keyboard module (Pico 2 W #2), a build option
tools/                 host-side Python tools (GPU table generator, VM assembler hzasm, examples)
docs/                  pointer to the design docs
```

## Opening the workspace

Open `haltz.code-workspace` in VS Code (File > Open Workspace from File...). Each firmware
project is its own root, so the PlatformIO and Raspberry Pi Pico extensions each find their
projects. Install the recommended extensions when VS Code offers them: PlatformIO IDE,
Raspberry Pi Pico, C/C++, CMake Tools, Python.

The workspace has the tasks **build cpu**, **build io**, **build gpu** and **test shared**
(Terminal > Run Task...). They expect `pio`, `cmake` and `ninja` on `PATH`; **build io** calls
io-esp32's own `pio` (see below). The PlatformIO extension provides `pio` in its own
terminals. The Pico extension keeps CMake and Ninja under `~/.pico-sdk/`.

## Building

Run all commands from the repo root.

Each ESP project has its own PlatformIO folder (`core_dir` in its `platformio.ini`), because
the two use different versions of the same packages and would otherwise keep replacing each
other's copies (and those of your other PlatformIO projects) in `~/.platformio`:

| Project | Platform | ESP-IDF | PlatformIO folder | Build with |
|---|---|---|---|---|
| cpu-s3 | `espressif32 @ 6.13.0` | 5.5.3 | `~/.platformio-haltz-cpu` | normal `pio` (Core 6.2.0) |
| io-esp32 | pioarduino `55.03.31-2` (template pin) | 5.5.1 | `~/.platformio-haltz-io` | `~/.platformio-haltz-io/penv/bin/pio` |

**cpu-s3:**

```bash
pio run -d firmware/cpu-s3
```

**io-esp32:**

```bash
~/.platformio-haltz-io/penv/bin/pio run -d firmware/io-esp32
```

io-esp32 needs pioarduino's fork of PlatformIO Core (6.1.18, it pins SCons 4.8.1). The fork
lives only in `~/.platformio-haltz-io/penv`, so your normal `pio` stays the official one. The
PlatformIO IDE buttons use the normal `pio`, so build io-esp32 with the **build io** task or
the command above. To recreate that environment on a new machine:

```bash
~/.platformio/python3/bin/python3 -m venv ~/.platformio-haltz-io/penv
```

```bash
~/.platformio-haltz-io/penv/bin/python -m pip install https://github.com/pioarduino/platformio-core/archive/refs/tags/v6.1.18.zip
```

The first build of each project downloads its ESP-IDF and toolchains (several GB; keep
~12 GB free for both).

After changing a `sdkconfig.defaults`, delete the generated config
(`firmware/cpu-s3/sdkconfig.cpu` or `firmware/io-esp32/sdkconfig.esp32dev`) before building.
ESP-IDF only takes defaults for options that aren't in the generated file yet, so changed
values would otherwise be ignored.

Serial ports: on macOS they look like `/dev/cu.usbserial-…` (USB-UART chip, e.g. the
DevKits' UART port) or `/dev/cu.usbmodem…` (native USB, e.g. the S3's USB port), on Windows
`COMx`. List them with `pio device list`, then set `upload_port` / `monitor_port` in each
`platformio.ini`.

If the cpu-s3 build stops at `bootloader.bin` with `No module named 'intelhex'`, the esptool
shipped with espressif32 6.13.0 is missing a dependency. Install it into PlatformIO's own
Python once:

```bash
~/.platformio/penv/bin/python -m pip install intelhex
```

Both ESP projects add `shared/haltz_proto` with `list(APPEND EXTRA_COMPONENT_DIRS ...)`.
Keep it an append: PlatformIO passes its own source folder in that variable, and `set()`
would drop it ("Couldn't find the main target of the project!").

`firmware/io-esp32` is a plain copy (no submodules) of
[esp-idf-arduino-bluepad32-template](https://github.com/ricardoquesada/esp-idf-arduino-bluepad32-template)
at commit `2c881858` (2026-10-13), with `components/arduino` and `external/btstack` from its
submodules. Its platform pin (pioarduino `55.03.31-2`, ESP-IDF 5.5) is kept as the template
ships it. HALTZ changes: only the `esp32dev` environment, the `haltz_proto` component, and
the HALTZ files in `main/`. Bluepad32 runs with HALTZ's own platform (`main/haltz_platform.c`)
instead of the template's Arduino one, so the template's `main/sketch.cpp` is gone; the
platform doesn't delete the stored pairings at boot, so the keyboard reconnects after a reset.
One change inside the template: `components/bluepad32/bt/uni_bt_le.c` accepts advertisements
from bonded addresses that carry no appearance field (the keyboard sends those when it
reconnects outside pairing mode; without this they were dropped). Re-apply it after updating
the template. The optional btstack patch in `external/patches` (DualShock 3 support) is not
applied.

The I/O firmware implements `docs/io-protocol-v1.md`: the UART link to the S3, the stick,
knob and buttons, the two-voice sound sequencer and the status LED. On its console
(`/dev/cu.usbserial-…`, 115200, Bluepad32's prompt) HALTZ adds `io` (link and input state),
`io_watch` (print every input message), `io_test` (LED colours, every sound effect, a
two-voice tune; no S3 needed), `bt_scan on|off` and `bt_forget`. The sequencer and the LED
patterns also build on the PC with tests:

```bash
cmake -S firmware/io-esp32/test -B build-io-test
```

```bash
cmake --build build-io-test && ./build-io-test/io_fx_tests
```

The S3's bring-up screen shows the I/O link on rows 4-5, moves a pointer with the stick and
types the Bluetooth keyboard into its console window. Its I/O keys (on the S3's USB console):
`i` statistics, `p` test tune, `b` next sound effect, `l` next LED pattern, `c` stick centre,
`e` reset the I/O board, `k` link test.

VM programs (`docs/vm-v1.md` section 11): keys `1` HELLO, `2` SPIN (prints its speed), `3`
PLAY (stick, keys, sound, LED), `4` CUBE3D (the 3D layer: stick turns and walks, Esc quits),
`5` VISITORS (counts its runs in the save area; needs a card on HZI, flash on HZI+), `6`
BUSDEMO (one key, one character, one beep: for following the bus by eye on HZI+), then the
show programs `7` SORT, `8` MANDEL, `9` LIFE (the bring-up screen starts the first nine; the
HZI+ launcher lists all thirty-two on four pages: SNAKE, PIANO, SCOPE, STARS, BANNER, the 3D
games RACER, MAZE3D, METEOR, and the second set BLOCKS, BUNKER, SHADOW, VOXEL, PLASMA, FIRE,
MATRIX, SPIRO, FIREWORK, MAZEGEN, HANOI, BITS, BRICKS, CAVE, JUKEBOX; what each one shows:
`docs/hziplus-v1.md` section 6).
The program gets the screen and the Bluetooth keyboard. The
BOOT button or Ctrl+Alt+Backspace halts it and shows the monitor; then `c` continue, `n` step,
`x` end (keyboard or USB console; `h` halts from the USB console too). After changing an
example in `tools/vm-examples`, run `python3 tools/gen_vm_builtin.py`.

3D models for programs (`docs/gpu-hdmi-3d-v1.md`): `tools/gen_mesh.py` turns a Wavefront
`.obj` file, or a built-in cube, sphere or floor, into the vertex and triangle tables the
G3D_VERTS / G3D_TRIS system calls take (or C arrays for `gpu3d_load_mesh()`):

```bash
python3 tools/gen_mesh.py model.obj --label ship --fit 100 > ship.s
```

PC tests for the S3's portable code (shadow replay, console, demo, keyboard decoding):

```bash
cmake -S firmware/cpu-s3/test -B build-cpu-test && cmake --build build-cpu-test
```

```bash
./build-cpu-test/cpu_io_tests
```

Cartridges (RC522 on SPI host B, MIFARE Classic 1K; `docs/vm-v1.md` sections 7, 8 and 11):
the bring-up screen starts the reader and prints its chip version. `u` reads the card in the
slot (UID, title, type, CRC) and runs a CODE program, which then gets the card's save area;
`w` twice writes the built-in HELLO to the card (the burner, for testing). Cards keep their
transport key FF FF FF FF FF FF for now. `./build-cpu-test/cpu_cart_tests` checks the MIFARE
and cartridge code against a simulated card.

Burning your own program onto a card (bring-up screen showing, card in the slot, serial
monitor closed; images up to 624 body bytes):

```bash
python3 tools/hzasm.py tools/vm-examples/play.s && python3 tools/hzburn.py tools/vm-examples/play.hzp -p /dev/cu.usbmodem1301
```

`python3 tools/test_hzburn.py` tests the tool without a board.

**gpu-pico** (Pico SDK 2.3.1, board `pico2_w`, platform `rp2350-arm-s`): open the
`gpu-pico` folder with the Raspberry Pi Pico extension and press *Compile*, or from a shell:

```bash
cmake -S firmware/gpu-pico -B firmware/gpu-pico/build -G Ninja
```

```bash
cmake --build firmware/gpu-pico/build
```

Without the extension, set `PICO_SDK_PATH` to your SDK checkout first. The output is
`firmware/gpu-pico/build/haltz_gpu.uf2` (plus `.elf` for the debug probe).

Two CMake options pick the board setup (`docs/gpu-hdmi-3d-v1.md`, bring-up step 1):
`HALTZ_GPU_WIRING` is 2 by default, the HDMI-ready pins (S3 link on GP4-GP7, TFT CS/DC/RST on
GP9/GP8/GP26), or 1 for the original wiring-v1 pins. `HALTZ_GPU_SYS_MHZ` is 252 by default (the
clock HDMI needs) or 150. Until the wires are moved, build for the original pins (the clock
can already be tested at 252 MHz):

```bash
cmake -S firmware/gpu-pico -B firmware/gpu-pico/build -G Ninja -DHALTZ_GPU_WIRING=1
```

The options are cached in the build folder: switch back with `-DHALTZ_GPU_WIRING=2`. The
banner (`v` on the console) shows the clocks, the core voltage, the flash clock and the pins.

HDMI (wiring 2 and 252 MHz; the cable is in `docs/gpu-hdmi-3d-v1.md` section 2): the build
also makes `haltz_gpu_hdmi_test.uf2`, a test firmware that only drives HDMI (keys `p` next
picture, `a` animation, `d` / `f` pin drive strength and slew, `s` statistics). Check the
cable with it first, then flash `haltz_gpu.uf2`: with `HALTZ_GPU_HDMI` (on by default for
this setup) the picture goes to HDMI at 60 fps and the TFT mirrors it (`m` on the console
turns the mirror off). `3` on the GPU console runs a 3D demo (before the S3 connects).

The GPU firmware implements `docs/gpu-protocol-v1.md`. After flashing it, the TFT shows a
boot screen (version, a row of colour blocks to check the panel colours, "waiting for
CPU...").

Flashing Pico #1 over its own USB cable (no debug probe needed). The first time, the board
still runs firmware without USB, so hold **BOOTSEL** while plugging it in, then:

```bash
~/.pico-sdk/picotool/2.3.1/picotool/picotool load -x firmware/gpu-pico/build/haltz_gpu.uf2
```

(or drag the `.uf2` onto the `RP2350` drive). After that the GPU firmware itself lets picotool
restart it into BOOTSEL, so updates need no button: add `-f`.

```bash
~/.pico-sdk/picotool/2.3.1/picotool/picotool load -f -x firmware/gpu-pico/build/haltz_gpu.uf2
```

Console: the same USB cable is a serial port (`/dev/cu.usbmodem…`; the S3's native USB is one
too, so compare `ls /dev/cu.usbmodem*` with Pico #1 unplugged and plugged in). The same
console also comes out on UART0 (GP0/GP1) for a debug probe, if one is ever wired.

```bash
~/.platformio/penv/bin/pio device monitor -p /dev/cu.usbmodemXXXX -b 115200
```

Opening the port prints the banner. Keys work without Enter: `d` runs a demo that uses every
layer (bitmap, scrolling tiles, sprites, text, blinking cursor; any key stops it), `s` prints
the link counters, `v` the banner again. Ctrl+C quits the monitor. The panel settings (`TFT_SPI_HZ`, `TFT_MADCTL`, `TFT_INVERT`, `TFT_BGR`) are at the
top of `firmware/gpu-pico/src/tft.h`. If the picture is garbled but the wiring test looked
fine, lower `TFT_SPI_HZ` (the real firmware runs the panel at 37.5 MHz, the wiring test at
15 MHz).

The GPU's picture state and renderer also build on the PC, with tests that check pixels and
write PNG pictures of the boot screen and a demo frame:

```bash
cmake -S firmware/gpu-pico/test -B build-gpu-test
```

```bash
cmake --build build-gpu-test
```

```bash
./build-gpu-test/gpu_render_tests build-gpu-test
```

Each firmware embeds the first 8 hex characters of the current git commit in its HELLO
message, or `00000000` if git isn't available.

## Wiring test firmware

Separate builds that check the wires of `docs/wiring-v1.md`, stage by stage. They are not the
real firmware: flash the normal builds back when the wiring is done.

| Board | Build | Checks |
|---|---|---|
| Pico #1 | `firmware/gpu-pico/build/haltz_gpu_wiring.uf2` (built with the normal gpu build) | Stage 2: TFT test pattern. The Pico end of stage 3. Stage 6: its console comes over the probe UART |
| ESP32 | `~/.platformio-haltz-io/penv/bin/pio run -d firmware/io-esp32 -e esp32dev_wiring -t upload -t monitor` | Stage 5: beep test, LED colours, live thumbstick / knob / stick button. The ESP32 end of stage 4 |
| S3 | `pio run -d firmware/cpu-s3 -e cpu_wiring -t upload -t monitor` | Stage 1: RC522 and power button. Stage 3: GPU link. Stage 4: I/O link |

Flash the Pico and ESP32 test builds first, then the S3: its tests run at boot. It prints
`[ OK ]` or `[FAIL]` for each wire, with the wire to check, and a summary. Press **BOOT** on
the S3 to run the tests again. A stage that isn't wired yet just shows FAIL or SKIP.
After the tests, the S3 prints power button presses and the UID of any card you tap.

How the link tests work: the Pico copies CS to FRAME and SCK to BUSY, then echoes SPI blocks
inverted (mode 3, 1 MHz); the ESP32 sends a boot banner and echoes UART bytes inverted
(115200). The S3 also pulses RESET and EN and checks that the other board stops and restarts.
If the GPU link fails, the Pico console shows what it received on each line.

The TFT pattern is full red, green, blue, white, black, then colour bars with a white frame
and corner squares (red top-left, green top-right, blue bottom-left), then a backlight fade.
Wrong colours or orientation are settings, not wiring: change `TFT_INVERT`, `TFT_BGR` or
`TFT_MADCTL` at the top of `firmware/gpu-pico/src/wiring_test.c`. A white screen with no
pattern means SCK, MOSI, CS, DC or RES; a dark screen means BL or power.

Stage 6 (SWD) is checked by flashing Pico #1 through the probe.

## Shared library tests (PC)

```bash
cmake -S shared/haltz_proto -B build-host -DHALTZ_BUILD_TESTS=ON
```

```bash
cmake --build build-host
```

```bash
./build-host/haltz_proto_tests
```

The same build makes `hzrun`, which runs HALTZ VM programs on the PC (`docs/vm-v1.md`).
Assemble an example and run it:

```bash
python3 tools/hzasm.py tools/vm-examples/hello.s && ./build-host/hzrun tools/vm-examples/hello.hzp
```

Assembler tests (need the `hzrun` built above):

```bash
python3 tools/test_hzasm.py
```

## HZI+, the exhibition build

`docs/hziplus-v1.md` (design) and `docs/wiring-plus-v1.md` (knobs, LEDs, link bars). Built
so far: every board's plus build. The S3 shows the launcher instead of the bring-up screen (no card
slot, programs' saves in NVS) and reads the front panel: the CPU knob paces the VM (0-7 paused, STEP
runs one instruction), 24 LEDs show the PC and the opcode (three 74HC595s). The GPU knob caps the
frame rate (0.5-60 fps), the I/O knob slows input sampling, tunes and LED patterns. The GPU and I/O
modules drive 16 LEDs each through 595s (`haltz/leds_plus.h`). The bottom row is a status line
(module speeds and link traffic), and after 2 minutes without input the demos take turns (attract
mode). Thirty-two built-in programs on four pages of the launcher (left / right turn the page),
twenty-six of them made for the show: SORT, MANDEL, LIFE, SNAKE, PIANO, SCOPE, STARS, BANNER,
the 3D games RACER, MAZE3D, METEOR, and BLOCKS, BUNKER (a ray-cast shooter), SHADOW (1-bit
video streamed from flash), VOXEL, PLASMA, FIRE, MATRIX, SPIRO, FIREWORK, MAZEGEN, HANOI, BITS,
BRICKS, CAVE, JUKEBOX (`docs/hziplus-v1.md` section 6 says which knob to turn for each). The games play themselves until someone takes over, and keep their best score in flash. Protocol v5: flash all three boards. The plus
builds read knobs that only exist on the HZI+ modules; without a knob wired the ADC pin floats, so
use the normal builds on a plain HALTZ.

```bash
~/.platformio/penv/bin/pio run -d firmware/cpu-s3 -e cpu_plus -t upload -t monitor
```

```bash
cmake -S firmware/gpu-pico -B firmware/gpu-pico/build-plus -G Ninja -DHALTZ_PLUS=ON
```

```bash
cmake --build firmware/gpu-pico/build-plus
```

```bash
~/.platformio-haltz-io/penv/bin/pio run -d firmware/io-esp32 -e esp32dev_plus -t upload
```

The keyboard is a Bluetooth keyboard, as on HZI (`docs/hziplus-v1.md` section 4, rev 8): pair it
from the I/O board's USB console (`bt_scan on`, the keyboard in pairing mode; the pairing is kept).
**Ctrl+Alt+Esc** (or the Application key) goes back to the launcher, **Ctrl+Alt+Backspace** (or
Pause, or the S3's BOOT button) halts the program. On the S3's USB console the digits start programs
and `h` `c` `n` `x` `d` drive the monitor; the console log is still printed there but not on the
screen. Knob changes are printed on the consoles (`gpu: GPU knob ...`, `io: I/O knob ...`). The GPU's
plus firmware is `firmware/gpu-pico/build-plus/haltz_gpu.uf2` (flash it as in the gpu-pico section).

The matrix keyboard module (Pico 2 W #2) that HZI+ had until rev 7 turned out too awkward to use. It
is kept as a build option: the I/O board's env `esp32dev_plus_kbd` runs its keyboard link (UART1,
GPIO13 / GPIO4, reset on GPIO27) next to Bluetooth, and the keyboard has its own firmware, which
replaces the debug probe firmware on that board:

```bash
~/.platformio-haltz-io/penv/bin/pio run -d firmware/io-esp32 -e esp32dev_plus_kbd -t upload
```

```bash
cmake -S firmware/kbd-pico -B firmware/kbd-pico/build -G Ninja
```

```bash
cmake --build firmware/kbd-pico/build
```

Flash `firmware/kbd-pico/build/haltz_kbd.uf2` like the GPU's (BOOTSEL, or picotool). Its USB
console: `s` scan and link statistics, `k` the key state; its HALT and MENU keys send Pause and
Application. PC tests of its key logic:

```bash
cmake -S firmware/kbd-pico/test -B build-kbd-test && cmake --build build-kbd-test && ./build-kbd-test/kbd_keys_tests
```

## Simulator (no boards needed)

`hzsim` is the whole computer in a window on the PC: the S3's own VM task, system calls,
console and keyboard decoding, the GPU's picture state and renderer, and the I/O board's sound
sequencer and LED patterns. Only the links and the hardware are simulated
(`tools/hzsim/sim_gpu.c`, `sim_io.c`, and an ESP-IDF / FreeRTOS shim). It needs SDL2
(`brew install sdl2`; already on HZI).

```bash
cmake -S tools/hzsim -B build-sim -DCMAKE_PREFIX_PATH=/opt/homebrew
```

```bash
cmake --build build-sim
```

```bash
./build-sim/hzsim
```

Without a file it shows the launcher (the firmware's `launcher.c`, as on HZI+) with the
built-in programs: up / down and Enter, or the keys `1`-`5`; with a `.hzp` it runs that program
at once (`./build-sim/hzsim tools/vm-examples/play.hzp`). When the program ends, its last
screen stays until a key is pressed. hzsim is built as HZI+: no card slot, and programs' save
areas live in memory, or in a file with `-s saves.bin` (kept between runs).

| PC | HALTZ |
|---|---|
| keyboard | the Bluetooth keyboard (Ctrl+Option+Backspace halts, Ctrl+Option+Esc or the Menu key: back to the launcher) |
| F12, held | BOOT button: halt, the monitor shows (C continue, N step, X end) |
| left mouse button, dragged | thumbstick, from the screen's centre (80 pixels = full) |
| right mouse button | stick click |
| mouse wheel | knob |
| F11 | screenshot (`hzsim-001.png`, ...) |
| the terminal (type, then Enter) | the S3's USB console: `h` `c` `n` `x` `d` |

The line under the screen shows the LED, the two buzzer voices (Hz), the knob and the stick.
The VM runs at the Mac's speed (much faster than the S3 will) and the panel at 60 Hz, so
use it to check behaviour, not timing. Options: `-z N` window scale, `-m` no sound, and for
scripts `-H` (no window, no sound), `-k TEXT` (type keys), `-f N` (quit after N frames),
`-o shot.png` (save the screen at the end; `\034` `\035` `\036` `\037` in `-k` are the arrows
right, left, up, down, `\002` Ctrl+Alt+Esc and `\003` Ctrl+Alt+Backspace), `-s saves.bin` (save areas), `-c N` (the HZI+
CPU knob, 0-255; F5 / F6 turn it in the window, F7 or `S` in the terminal is STEP), `-b N` (the
bus knob; F8 / F9; below 240 frames take their real time on the wires), `-a I[:R]`
(attract mode after I seconds without input, each demo R seconds; `\001` in `-k` waits a
second). Under the screen: the knobs, then the module LEDs as `*` and `.` (PC and opcode as
numbers, the GPU and I/O strips first LED on the left). Tests:

```bash
python3 tools/test_hzsim.py
```

## Flashing the debug probe (Pico 2 W #2)

HZI+ uses a Bluetooth keyboard, so Pico #2 can stay the probe. Only the keyboard module option
(`firmware/kbd-pico`, see the HZI+ section) turns it into the keyboard.

1. Download the Pico 2 build of debugprobe (`debugprobe_on_pico2.uf2`) from the
   [Raspberry Pi debugprobe releases](https://github.com/raspberrypi/debugprobe/releases).
2. Hold the **BOOTSEL** button on Pico #2 and plug it into USB. It mounts as a drive
   (`RP2350`).
3. Drag the `.uf2` file onto that drive. The board reboots as a CMSIS-DAP probe with a
   USB serial port.
4. Wire it to Pico #1: probe SWD to the Pico #1 SWD pads, and probe UART to Pico #1 GP0 (TX)
   / GP1 (RX), which carries the GPU's stdio.
