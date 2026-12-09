# HZI+ v1: the exhibition build of HALTZ (proposal)

Status: draft, rev 8, 2026-12-10. **All the software is written** (PC tests and hzsim pass, every
firmware builds); **none of it has run on the boards yet**. What is left: the hardware (build
order step 6), the HDMI bring-up, and the board checks in section 8.
Rev 8: the keyboard is a **Bluetooth keyboard** again (section 4): the matrix keyboard module was
too awkward to use. It stays in the code as a build option (`esp32dev_plus_kbd`, `firmware/kbd-pico`).
MENU = Ctrl+Alt+Esc, HALT = Ctrl+Alt+Backspace; the I/O module's keyboard LEDs follow the Bluetooth
keyboard; the keyboard knob, the keyboard link and its link bar are gone; Pico 2 W #2 is free again.
Rev 7: fifteen more show programs (section 6, item 5: BLOCKS, BUNKER, SHADOW, VOXEL and more),
launcher up to 40 programs (four pages), attract mode takes turns with 23 demos.
Rev 6: three 3D games (RACER, MAZE3D, METEOR: section 6, item 5); attract mode takes turns
with twelve demos, the 3D games first.
Rev 5: eight show programs (section 6, item 5), launcher pages, attract mode takes turns
with nine demos.
Rev 4: status line, attract mode, BUS DEMO (section 6); module LEDs through 74HC595s and the
24-LED front panel (section 5); the bus knob with LINK_RATE, SLOW and VISIBLE links (section 5);
FRAME stretched to 8 ms, RUN/HALT LED, the power button; open questions 2 and 3 answered; the
board checklist (section 8).
Rev 3: keyboard firmware `firmware/kbd-pico`, the I/O board's keyboard link (`kb_link.c`), HALT =
HID Pause, MENU = HID Application; the Fn layer as built.
Rev 2: the keyboard board is Pico 2 W #2. The GPU knob caps the frame rate (it doesn't slow single
commands: the GPU answers status requests in its command stream, so slowing commands would stall
them). SPEED carries a step time (interval_ms), and the S3 adds it to its deadlines. Pins and circuits: wiring-plus-v1.md.
Decided 2026-12-09: HALTZ goes on show. The exhibition version is called **HZI+**. It keeps the
four boards and the protocol rules, and adds what a visitor needs to *see* the computer work:
1. No cartridges: every program is built into the S3's flash.
2. The computer is split into modules you can point at: CPU, GPU, I/O, and the keyboard.
3. LEDs on the wires between the modules, and a speed knob on every module, so a visitor can
   slow one module down and watch what it does (down to single bits on the wires).
4. ~~A wired keyboard made of three 4x4 key matrices plus loose push buttons.~~ Rev 8: a Bluetooth
   keyboard, as on HZI (section 4). The matrix keyboard is a build option.

Decisions taken with the user:
- The wire LEDs show **real bits**: the bus can go slow enough (a few bits per second) to follow
  each bit by eye. This needs a bit-banged link mode and protocol v5 (section 5).
- Cartridge reader and Bluetooth keyboard stay in the code **as build options**. HZI (the
  original) still builds and runs unchanged; HZI+ is a build variant, not a fork.
- Keypads on hand: two tact-switch modules and one membrane pad, all plain 8-pin 4x4 matrices
  without diodes, plus about 20 loose tact switches.
- Keyboard controller board: **Pico 2 W #2** (decided 2026-12-09, section 4). Rev 8: only with the
  keyboard module option; otherwise Pico #2 is the debug probe again.
- Rev 8 (2026-12-10): **back to a Bluetooth keyboard.** On the matrix pads (stiff tact switches,
  sticker labels, sticky modifiers, one key at a time) the programs and games were too awkward to
  play.

## 0. Feasibility in short
| Change | Verdict | Why |
|---|---|---|
| No cartridges | Easy | `vm_builtin.c` (written by `tools/gen_vm_builtin.py`) already builds whole program images into the firmware. A launcher menu replaces the card slot; saves go to NVS, so the LittleFS download is not needed. The RC522's five S3 pins come free. |
| Modules | Easy, mostly mechanical | The firmware is already one project per board. A module is a board plus its knob, LEDs, label and connectors. |
| Wire LEDs + speed knobs | Doable, the biggest job | Today's link health checks reset a peer that is slow (GPU: BUSY 200 ms, no STATUS 1 s, no FRAME 500 ms; I/O: nothing for 1.5 s). Slowing a module on purpose needs protocol v5, so all boards get re-flashed. The S3's hardware SPI can't go below about 78 kHz (register check below), so visible bits need bit-banging. |
| Matrix keyboard (rev 8: an option, replaced by the Bluetooth keyboard) | Doable, needs one more board | The I/O ESP32 has 8 free pins; 48 keys as 4 rows x 12 columns need 16. A keyboard module scans the keys and talks to the I/O board, which forwards the keys as the usual IO_KEYS: the S3 doesn't change. |

S3 SPI clock limit: `SPI_CLKDIV_PRE` is 4 bits (divide by up to 16) and `SPI_CLKCNT_N` 6 bits
(up to 64), so the slowest hardware clock is 80 MHz / 1024, about 78 kHz (ESP-IDF register header
`soc/esp32s3/register/soc/spi_reg.h`). The Pico's SPI slave has no lower limit: it is clocked by SCK.

## 1. Build variant
- S3: PlatformIO env `cpu_plus` (extends `cpu`) with `-DHALTZ_PLUS=1` (built 2026-12-09).
- Pico GPU: CMake option `HALTZ_PLUS` (OFF by default). I/O ESP32: env `esp32dev_plus` (the
  Bluetooth keyboard), or `esp32dev_plus_kbd` (`-DHALTZ_KBD_MODULE=1`: the keyboard module's link
  too). Keyboard module: its own firmware (section 4), only with that option.
- Banner and boot screen say "HZI+" in the plus build. `HALTZ_PROTO_VERSION` is shared, so once
  v5 lands both builds speak v5.

## 2. No cartridges
Built 2026-12-09 (runs in hzsim; not yet run on the board).
- The cartridge files (`rc522.c`, `mifare.c`, `cart_card.c`, `cart_slot.c`, `burn_rx.c`) are still
  compiled in both builds, but HZI+ never starts them (no card polling, no "card pulled = halt",
  no burner: keys `u`, `w w` and the PC burner are not there) and the linker drops them.
- **Launcher** (`launcher.c`, the architecture's boot step 4 without "INSERT CARTRIDGE"): a list of
  `vm_builtins[]`: up / down + Enter or Space, or the number keys 1-9 and 0. More programs than
  one screen holds (10 with the firmware's four help lines, 9 in hzsim): pages, left / right (or
  PgUp / PgDn) turn them, the number keys count from the page's first program, up / down go on
  across pages (up to 30 programs). After a program ends its
  last picture stays with "Program ended. Press any key." The same file runs in hzsim. Each entry has
  a one-line description, kept next to the program's name in `tools/gen_vm_builtin.py`. There is no
  624-byte limit any more, only the VM's 64 KB.
- **The plus build's main loop** is `plus_run.c` (in place of the bring-up screen `gpu_bringup.c`):
  the console log keeps recording but is held off the screen; keyboard keys go to the launcher or
  the running program; on the USB console the digits start programs and h c n x d drive the monitor.
- **Saves** (`save_store.h`): SAVE_READ / SAVE_WRITE keep their meaning and the 96-byte size of the
  card save area. A program that isn't from a card gets an area in NVS (`save_nvs.c`, namespace
  `save`, key "sv" + the FNV-1a hash of the title in hex, since NVS keys are at most 15 characters).
  A new area reads as zeros. CART_INFO answers the image's type (CODE) and save size 96. The `nvs`
  partition (24 KB) holds them; `storage` stays free. hzsim keeps them in memory, or in a file with
  `-s FILE`. New built-in program VISITORS (`tools/vm-examples/visitors.s`) counts its runs there.
- Switches: `plus_config.h`: `HALTZ_PLUS` (0 unless the build sets it), `HALTZ_FLASH_SAVES`
  (follows `HALTZ_PLUS`). hzsim is built with `HALTZ_PLUS=1`.

## 3. Modules
| Module | Board | On the module |
|---|---|---|
| CPU | ESP32-S3 | power button, CPU speed knob, bus speed knob, front panel (24 LEDs: PC and opcode), STEP button, RUN/HALT LED |
| GPU | Pico 2 W #1 | TFT, HDMI out, GPU speed knob, 16 LEDs (receive ring, activity) |
| I/O | ESP32 DevKit V1 | thumbstick, knob (stays a program input), RGB LED, two buzzers, I/O speed knob, 16 LEDs (inputs, sound, links, sticky keys) |
| Keyboard | a Bluetooth keyboard (rev 8) | no board of its own: it pairs with the I/O board; its LEDs are on the I/O module |
- Each module sits on its own base plate with a printed label. Links between modules are cables
  with keyed connectors; every cable carries GND (wiring-v1 rule 2 still holds: all grounds joined).
- A **link bar** sits in the middle of each cable: a strip of perfboard with one LED and resistor
  per signal and the signal names printed next to them (circuits: wiring-plus-v1.md).
- LED colours per link: GPU link yellow, I/O link green, keyboard link orange (module option only), reset lines red (no blue or white: they need about 3 V and stay dark on 3.3 V signals).
- Power: one powered USB hub with a single switch (wiring-v1 rule 1 still holds: never join VBUS).

## 4. Keyboard
### Bluetooth keyboard (rev 8, the HZI+ keyboard)
Decided 2026-12-10: the matrix keyboard below was built and tried, and it was too awkward to use,
so HZI+ goes back to a Bluetooth keyboard, as on HZI. Nothing new on the S3's side: keys come in
IO_KEYS as always (`io_keys.c`).
- **Pairing**: the I/O board's Bluepad32, as on HZI. I/O console `bt_scan on`, the keyboard in
  pairing mode; the pairing is kept in flash (`bt_forget` clears it). More than one keyboard may be
  paired: their keys are merged.
- **Which keyboard**: one with Esc, arrows and a Backspace that is easy to find. Most have no
  Application or Pause key, so:
  - **HALT** = **Ctrl+Alt+Backspace** (Pause still works). The S3's BOOT button halts too.
  - **MENU** = **Ctrl+Alt+Esc** (the Application key still works): `launcher_menu_key()`. The
    launcher's help lines say both.
- **Module LEDs**: chip 1 of the I/O strip, bits 3-7 follow the Bluetooth keyboard: keyboard
  connected, a key report came (held 80 ms), Shift held, Ctrl held, Alt held
  (`haltz/leds_plus.h`, `io_link.c`). A visitor pressing Ctrl+Alt sees two lamps light before
  the third key.
- **Bus knob**: Bluetooth is no wire. A key reaches the I/O board at full speed and slows down
  only on the I/O link; BUS DEMO's path is key -> radio -> I/O -> I/O link -> CPU -> GPU link ->
  screen.
- **Gone with the module**: the keyboard's scan knob (four knobs now), the keyboard link and its
  link bar, the matrix LEDs, the sticky Shift / Ctrl / Fn. Freed: Pico 2 W #2 (back to the debug
  probe), ESP32 GPIO13, GPIO4 and GPIO27.
- **At the show**: a Bluetooth keyboard sleeps after some minutes without a key; the first key
  wakes it and it reconnects (that key may be lost). Fresh batteries (or a keyboard that charges
  over USB from the hub), and tie it to the table.
- **The option**: env `esp32dev_plus_kbd` and `haltz_kbd.uf2` bring the matrix keyboard back as
  described below; then both keyboards work at once (merged).

### Option: the matrix keyboard module (rev 2-7)
Kept in the code as a build option (`HALTZ_KBD_MODULE`), not used by HZI+ since rev 8.
#### Board
**Pico 2 W #2** (decided 2026-12-09). 3.3 V logic, 26 GPIOs, 3 ADC inputs, Pico SDK already in the repo.
At the exhibition it isn't needed as a debug probe; during development Pico #1 can be flashed by
UF2 as now. (Considered: the Arduino UNO (20 pins: 16 for the matrix leaves room for only two loose
keys, and its 5 V TX needs a 1 k / 2 k divider into the ESP32). The WEMOS D1 R1 (ESP8266) and
micro:bit don't have enough easy pins.)

#### Matrix
- The three pads become one matrix of **4 rows x 12 columns**: each pad's row pins are joined
  to the other pads' row pins; each pad keeps its own 4 columns. 16 pins, 48 keys.
- Scanning: one column at a time is driven LOW, the others are released (input); rows are inputs
  with pull-ups. A pressed key pulls its row LOW while its column is driven.
- Scanning as built (`firmware/kbd-pico/src/main.c`): the driven column stays LOW for a whole
  column step and the rows are read at its end, so the column LED stays lit for the step. After C11
  the loose keys are read and the whole scan goes to `kbd_scan()` (`kbd_keys.c`): a change counts
  after it reads the same in 2 whole scans (debounce).
- **Ghosting**: no pad has diodes, so three keys on the corners of a rectangle make the fourth
  corner look pressed. Two answers:
  1. The keys that are held together with others (Shift, Ctrl, Fn, Space, HALT, MENU) are loose
     tact switches, each on its own GPIO, outside the matrix. Then "modifiers + any two matrix
     keys" can never ghost.
  2. The firmware drops a scan where two rows close two or more of the same columns (a rectangle:
     some keys may be phantoms) and keeps the last good state. KB_STATUS counts them.
- HALT is a red key of its own: it sends HID **Pause** (0x48), which the S3 treats like
  Ctrl+Alt+Backspace (that combo still works on a Bluetooth keyboard). MENU sends HID
  **Application** (0x65): the launcher ends the program and shows the list (`launcher_menu_key()`).

#### Layout (48 matrix keys + 6 loose keys)
- Membrane pad (printed 1 2 3 A / 4 5 6 B / 7 8 9 C / * 0 # D): digits where they are printed;
  A B C D = up / down / left / right; * = Esc; # = Enter.
- Tact pad 1 and 2 (32 keys): the 26 letters, then Backspace, Tab, `.`, `,`, `-`, `/`. Labels are
  stickers.
- Loose keys: Shift, Ctrl, Fn, Space, MENU, HALT.
- Shift + digits give `! @ # $ % ^ & * ( )` (the S3 decodes Shift as on any keyboard).
- Fn layer (built, `kbd_keys.c`): digits = F1..F10, arrows = PgUp / PgDn / Home / End, `*` = `` ` ``,
  `#` = `=`; A `;`, B `'`, C `[`, D `]`, E `\`, F `=`, G `` ` ``; Backspace = Delete, Tab = Insert.
  The tables are in one place in `kbd_keys.c`: if a pad turns out wired another way, change them
  there.
- Shift, Ctrl and Fn are also **sticky**: tap once and the next key gets them (a second tap takes
  it back; held with a key they work as usual). Easier for visitors, who press one key at a time.
- At most 10 keys go out at once (IO_KEYS); HALT first, so it always gets through.

#### Keyboard link (keyboard -> I/O board)
- UART at 115200 8N1, same frame format as every link (`SYNC 0xA5 | TYPE | LEN | PAYLOAD | CRC8`),
  keyboard TX -> ESP32 UART1 RX. A second wire back (ESP32 TX -> keyboard RX) carries the I/O
  board's HELLO (and LINK_RATE later); the I/O board resets the keyboard (ESP32 GPIO27 -> Pico
  RUN, open-drain). Constants and KB_STATUS: `shared/haltz_proto/include/haltz/kbd.h`.
- Built: keyboard side `firmware/kbd-pico` (Pico SDK, `haltz_kbd.uf2`; console on its USB port:
  `s` stats, `k` key state); I/O side `firmware/io-esp32/main/kb_link.c` (env
  `esp32dev_plus_kbd` only):
  HELLO every 100 ms until the keyboard answers, reset after 1.5 s of silence, keyboard missing
  after 3 tries (retried every 10 s). Its keys are merged ahead of the Bluetooth slots, and IO_STATUS
  says "keyboard" while the link is up.
- Messages (new range 0x70-0x7F for the keyboard link, appended to `msg_ids.def`; 0x40-0x6F is the I/O link's):
  - `KB_KEYS` (0x70): exactly the IO_KEYS payload (modifier byte + up to 10 HID usages). Sent on
    every change and every 250 ms. The I/O board merges it with the Bluetooth keyboard (if that
    build has one) and sends the usual IO_KEYS to the S3.
  - `KB_STATUS` (0x7F): uptime, scan rate, ghost rejects, CRC errors. Every 250 ms.
  - HELLO and SPEED as on the other links (board id `HALTZ_BOARD_KBD` = 4); SPEED's interval_ms
    is one column step. LINK_RATE with the bus knob (step 5).
- The S3 sees keys exactly as before: `io_keys.c` and VM programs don't change.

## 5. Speed knobs and visible links
### Five knobs (four since rev 8)
Each knob is read by its own module and sets that module's "clock". All are 10 k pots on an ADC
input, read as 0-255 with the same smoothing as the existing knob. Curves are logarithmic.
| Knob | Read by | What it slows | Range |
|---|---|---|---|
| CPU | S3 | VM instructions per second | 0-7: paused (STEP runs one instruction); then 1 to 100 000 ips; 248-255: full speed |
| GPU | Pico #1 | frames per second (each PRESENT is held until its time) | 0-7: 0.5 fps; then 0.5 to 60 fps; 248-255: no cap |
| I/O | ESP32 | input sampling (stick, knob, buttons), tune tempo, LED pattern speed | 2 % to 100 %: input every 500 ms to 10 ms, tunes at 1/10 to 1x |
| Keyboard (module option only) | keyboard | column steps per second | 2 to 2 000 per s (full: one whole scan per 6 ms) |
| Bus | S3 | bit rate of the GPU, I/O and keyboard links | see below |
The original knob on the I/O board (GPIO36) keeps its job as a program input (paddle, volume).
All boards turn knob positions into speeds with one function, `haltz_knob_curve()`
(`shared/haltz_proto/include/haltz/speed.h`): 0-7 bottom, 8-247 geometric, 248-255 full.

Built (2026-12-09), plus builds only (the original builds don't read the knob pins):
| Board | Code | PC test |
|---|---|---|
| S3 | `vm_pace.c` (VM pacing), `panel.c` (knobs on GPIO1/2, 24 LEDs on a 595 chain, STEP on GPIO41), `vm_task.c` | `cpu_pace_tests`, hzsim (`-c N`, F5/F6, F7) |
| S3 | `gpu.c`: deadlines + the GPU's interval_ms; `gpu.c`, `io.c`: SPEED in the stats | |
| Pico #1 | `gpu_speed.c` (cap, announce), `main.c` (knob on GP28, held PRESENT); CMake `-DHALTZ_PLUS=ON` | `gpu_speed_tests` |
| I/O | `io_speed.c` (sample time, tempo), `io_link.c`, `io_fx.c` (slowed clock), `io_input.c` (knob on GPIO39); env `esp32dev_plus` | `io_speed_tests` |

What a visitor sees:
- CPU slow: the front panel counts through the program; the screen updates one draw at a time.
- GPU slow: the picture changes a few times a second or less, and **the CPU waits for each frame**
  (its next PRESENT waits for the last one's FRAME pulse). A program that draws a lot between frames
  also fills the GPU's receive ring: BUSY lights up. Sound and keys still work, because they don't
  go through the GPU.
- I/O slow: the stick lags, tunes play slower.
- Keyboard slow (module option): the column LEDs walk across the matrix; pressing a key lights its
  row only when the scan reaches its column.

### Bus knob: three ranges
| Range | Knob | GPU link (SPI) | I/O and keyboard links (UART) | What the LEDs show |
|---|---|---|---|---|
| FAST | 240-255 | 10 MHz (as now) | 115 200 baud | steady glow while busy |
| SLOW | 120-239 | 78 kHz .. 5 MHz, hardware | 1 200 .. 57 600 baud, hardware | flicker per message |
| VISIBLE | 0-119 | 2 .. 50 bit/s, S3 bit-bangs SCK/MOSI/CS and reads MISO | 2 .. 50 bit/s, software UART at both ends | every bit |
- The keyboard link (module option) follows the I/O link: the I/O board passes the rate on. The
  Bluetooth keyboard has no wire: its keys slow down only on the I/O link.
- At VISIBLE speed a normal frame takes minutes. A built-in **BUS DEMO** program sends tiny
  messages only (one character per key, one beep), so the whole path key -> I/O -> I/O link ->
  CPU -> GPU link -> screen can be followed by eye (with the module: the keyboard link first).
- **Built 2026-12-09 (PC tests and hzsim; the board code compiles but has never run):**
  - Shared, platform-free (`haltz_proto`, tested in `haltz_proto_tests`): `haltz/linkrate.h`
    (the knob is read in steps of 8, 15 steps per range, geometric; `haltz_lr_t`, the switch,
    keepalive and fallback rules every link end follows), `haltz/softlink.h` (the software UART,
    4 ticks per bit, re-syncs on every start bit; the mode 3 bit-bang SPI master, 2 ticks per
    bit), LINK_RATE in `msgs.c`.
  - `shared/haltz_esp` (ESP-IDF component for the S3 and the I/O board): `haltz_esp_uart`, a link
    UART that runs on the hardware at FAST / SLOW and as the software UART (esp_timer, TX pin
    taken over as a GPIO, the UART's receiver off) at VISIBLE.
  - S3 `gpu.c` (HZI+ builds): every 300 ms the bus knob; a new rate goes to the GPU as LINK_RATE
    at the old rate, then SLOW re-adds the SPI device at the new clock and VISIBLE frees the SPI
    host and clocks SCK / MOSI / CS from an esp_timer. VISIBLE polls are 4 bytes, GPU_STATUS_REQ
    once a minute; all health deadlines get two whole transactions at the bus rate. A reset goes
    back to FAST.
  - S3 `io.c`: LINK_RATE, the board's ACK, switch; while slowed a keepalive (the same LINK_RATE
    again) when nothing was sent for a third of the fallback time; silent for the fallback time:
    FAST and a new handshake. I/O `io_link.c`: ACK at the old rate, switch, pass the rate to
    `kb_link.c`; periodic messages (IO_STATUS, SPEED, the refresh) every third of the fallback
    time and stick / knob changes only on an idle wire, so keys are never stuck behind them.
    I/O `kb_link.c` and the keyboard (`kbd-pico`, software UART on a repeating timer) do the same
    on the keyboard link. The GPU only prints the new rate.
  - hzsim (`sim_bus.c`): `-b N`, F8 / F9; every frame takes its time on its wire (one frame after
    the other), the VM waits for its drawing and sound, keys arrive after the I/O link (the
    Bluetooth keyboard); the second line under the screen shows the three wires' bits (G O I).

### Protocol v5 (shared by every link)
1. `LINK_RATE` (0x04, master -> peer, 5 bytes: `mode` 0 FAST / 1 SLOW / 2 VISIBLE, `bits_per_s`
   u32). The peer ACKs at the old rate; both switch right after the ACK. On the GPU link the Pico
   only notes the mode (it is the SPI slave and follows any clock); on UART links both ends switch.
   The master of the keyboard link is the I/O board. While slowed, the master sends the same
   LINK_RATE again as a keepalive when it has been quiet for a third of the fallback time.
   **Built.**
2. **Fallback**: a link always comes up at FAST (HELLO, handshake, replay). If no good frame
   arrives for max(3 s, 4 x the longest frame time at the new rate), both ends go back to FAST on
   their own, and the S3 starts a new handshake.
3. `SPEED` (0x05, peer -> S3, 4 bytes: `knob` u8, `flags` u8 (bit 0 = paused), `interval_ms` u16:
   the board's step time, one frame on the GPU, one input sample on the I/O board; 0 = full speed).
   Sent when the knob changes the speed, and just before every GPU_STATUS / IO_STATUS. **Built.**
   A board that slows down sends SPEED first and slows `HALTZ_SPEED_NOTICE_MS` (600 ms) later, so
   the S3 knows in time; speeding up is at once. At boot (before the first PRESENT) it applies at
   once: the S3 gets SPEED with the handshake's GPU_STATUS.
4. **Health deadlines grow.** The S3 keeps each check, but adds the peer's interval_ms (and later
   the time to send the longest expected frame at the current bit rate). **Built for the GPU:**
   BUSY stuck, no GPU_STATUS, no FRAME after PRESENT and `gpu_present()`'s wait all get
   + interval_ms. A held PRESENT also holds the GPU_STATUS_REQs behind it, which is why the STATUS
   deadline grows too. The I/O board needs nothing: it sends IO_STATUS every 250 ms at any speed.
5. **BUSY, FRAME and RESET are side wires**, not bus bits: they keep their timing at every bus
   rate. In VISIBLE mode the S3 relies on them for GPU health (BUSY stuck = scaled deadline;
   FRAME after PRESENT = scaled deadline) and sends STATUS_REQ only every 60 s.
6. VISIBLE mode on the GPU link: poll transactions shrink from 64 to 4 bytes, and the S3 polls only
   when it expects an answer.
7. `HALTZ_PROTO_VERSION` 4 -> 5 (**done**: SPEED, board id `HALTZ_BOARD_KBD` = 4; ID 0x04 kept for
   LINK_RATE). All boards are re-flashed together; a v4 board still works with a v5 S3 (no SPEED:
   full-speed deadlines), the S3 prints a version warning.

### Front panel (CPU module)
- 24 LEDs through three 74HC595s (decided 2026-12-09, open question 3: both): the VM's whole
  PC (16) and the opcode at it (8), every slice when the CPU knob slows the VM, every 20 ms at
  full speed. **Built** (`panel_show()`, hzsim shows them under the screen).
- STEP button: with the CPU knob at "paused", each press runs one instruction. **Built.** (Presses
  while not paused are dropped.) RUN/HALT LED: green running, red halted, dim blue idle, on the S3
  board's RGB LED (WS2812 on GPIO48; v1.1 DevKits have it on GPIO38: build with
  `-DPIN_RGB_LED=38`). **Built** (`panel_run_led()` over RMT; hzsim draws it at the end of the
  PC line).
- "Waiting for the GPU" LED (GPIO7, added 2026-12-10): lit while the VM is held up by the GPU
  (the last PRESENT's FRAME, a vsync, BUSY), so its glow is the share of time the CPU waits;
  turning the GPU knob down makes it glow brighter. Waits of the GPU driver task itself (link
  traffic) don't count. **Built** (`panel_gpu_wait()`, called from `gpu.c`; hzsim draws it amber
  left of the RUN/HALT LED, as bright as the share of the last window frame).
- FRAME on the link bar: the plus GPU stretches each FRAME pulse to 8 ms with an alarm (a new
  PRESENT during a pulse ends the old one first, so the S3 still counts every rising edge).
  **Built** (`link.c`).
- Power button (GPIO16, architecture-v1 "Power"): HZI+ turns off only after a 2 s hold
  (gracefully: the program ends, "Goodbye.", the power-down sound, LED off, the Pico and the
  ESP32 held in reset, deep sleep; a press wakes it). The original build: short press graceful,
  4 s forced. **Built** (`power.c`), both builds.

### Module LEDs (all modules)
Decided 2026-12-09: LEDs are plentiful (about 200 on hand), so every module shows what goes
on inside it. A signal on a wire gets its LED on the wire (link bars, buzzers, keys); a value
inside a chip goes out through a 74HC595 chain on three pins. **Built**: the bit meanings in
`haltz/leds_plus.h` (one place for firmware, hzsim and labels, PC test `module LEDs` in
`haltz_proto_tests`); S3 `panel.c`, GPU `gpu_leds.c`, I/O `io_leds.c` + `io_link.c`
(plus builds only); hzsim draws all of them. Rev 8: the I/O strip's keyboard LEDs follow the
Bluetooth keyboard (connected, report came, Shift / Ctrl / Alt held). With the module option the
keyboard's sticky Shift / Ctrl / Fn travel in KB_STATUS's flags (bits 1-3, sent at once on a
change) to the same LEDs: no length change.
Wiring, chips and the bit table: wiring-plus-v1.md "Module LEDs".

## 6. More for the exhibition
In order of value:
1. **Runs unattended.** Power on -> launcher. No input for 2 minutes -> attract mode: the demo
   programs take turns (RACER, BLOCKS, BUNKER, SNAKE, VOXEL, MAZE3D, PLASMA, SORT, SHADOW,
   METEOR, FIRE, STARS, BRICKS, PIANO, MAZEGEN, MANDEL, MATRIX, LIFE, CAVE, BANNER, FIREWORK,
   CUBE3D, BUS DEMO; rev 4 had CUBE3D, PLAY, BUS DEMO), any key returns to the launcher. Link recovery is
   already automatic. **Built** (`launcher.c`: `launcher_set_attract()`, `launcher_tick()`,
   `launcher_input()`; each demo 20 s; any key, console character or stick button ends it and
   is used up; hzsim `-a IDLE[:RUN]`, test in test_hzsim.py).
2. **Status line** on the screen's bottom row: every module's speed and messages per second
   (from the counters the GPU and I/O boards already send). Turning a knob changes the numbers.
   **Built** (`status_fmt.c` text, PC test `cpu_status_tests`; `status_line.c` measures every
   second). It is always on the launcher's list (the help lines moved up a row). Over a running
   program it shows only while a module is slowed (and 5 s after), or in attract mode: the VM
   task draws it between slices (`vm_set_status_line()`), keeps the covered cells and puts them
   back, and presents it itself if the program shows no frame for a second (paused CPU).
   Pages every 4 s: speeds (`CPU 1.2k/s GPU 60fps I/O 50/s BUS fast`), traffic (bytes and
   messages per second), and in attract mode "DEMO - press any key to choose". Known limit: a
   console program that scrolls moves the line up with its text until the next refresh.
   **BUS DEMO** is built too (`tools/vm-examples/busdemo.s`, built-in program 6): one key, one
   character (TEXT_PUT + PRESENT), one 40 ms beep; nobody typing for 3 s, it types "HZI+ HALTZ"
   itself, one character a second.
3. **HDMI to a big monitor.** The firmware is written (gpu-hdmi-3d-v1.md) but has not run on the
   board yet, and it needs the seven-wire move to wiring 2. Do this bring-up well before the show.
4. **Signage**: a printed block diagram of the modules and links, with the LED names. Attract mode
   can show the same diagram on the monitor.
5. **Show programs** (written 2026-12-09, run in hzsim; `tools/vm-examples`, built-in programs
   7-14). Each one shows one part of the computer best, and says on the screen what to do:

   | Program | What it shows | Turn this knob |
   |---|---|---|
   | SORT | bubble, insertion, selection sort and quicksort on 64 coloured bars; white marks under the two bars being compared, a flash and a beep per swap, both counted. Quicksort is recursive; Space leaves it from any depth (getsp / setsp) | CPU: one compare at a time. The program knob: 1-32 steps a frame |
   | MANDEL | the Mandelbrot set in 4.12 fixed point. MUL keeps 16 bits, so it fills a table of 16385 squares first (additions only) and needs no multiply: about 33 instructions a step; the main cardioid and bulb are found by a test. Four views, each timed on the screen (hzrun at 5 MIPS: 5 to 14 s) | CPU: the rows come slower |
   | LIFE | Conway's Game of Life, 64 x 46 cells; each generation counts 8 neighbours for 2944 cells and draws only the changes; a new board when it settles | CPU, GPU |
   | SNAKE | a game on the tile layer (patterns, TILE_FILL), the best score in the save area (flash); nobody playing, it plays itself (DEMO), and the demo's scores don't count | keyboard, stick |
   | PIANO | two octaves drawn on the bitmap; digits = white keys, letters = a pentatonic scale, the stick a theremin on voice B, the program knob the volume; after 5 s alone it plays Ode to Joy with the keys lighting up | I/O (sound) |
   | SCOPE | the stick's x and y and the program knob as scrolling traces (BMP_COPY), each key as a line with its HID usage code | I/O: the traces turn into stairs |
   | STARS | 80 stars projected from 3D every frame (lines from where they were, so fast stars streak), a ship sprite, the frames counted each second | GPU: the count drops |
   | BANNER | LED-dot letters, 4 x 4 tiles each (16 dot patterns made by the program), scrolled by the GPU with TILE_SCROLL; type a message and Enter | GPU, bus: little traffic |
   | RACER | a 3D game: a car on a three-lane road; left / right change lane, cones, crates and oncoming cars to dodge, coins to take, faster as the score grows. The car stays put and the world comes at it: road pieces and trees go back to the far end, obstacles come from a pool of objects | GPU (the 3D layer), keyboard |
   | MAZE3D | a 3D game: walk through a hedge maze to the gem. Each round a new maze (random depth-first walk) and its wall mesh, built by the program (only faces next to a path: about 300 quads); a map in the corner (M). The demo keeps its right hand on the hedge | CPU (building the maze), GPU |
   | METEOR | a 3D game: fly a ship, shoot the rocks (Space), three shields; hit rocks become growing explosions; stars on the bitmap layer behind the 3D layer | GPU, keyboard, stick |
   | BLOCKS | a falling-block stacking game (12 x 20 well, its own shapes' look and an original tune). Full rows flash and go; one BMP_COPY moves the rows above down. The demo is the CPU playing: for each shape it rates every turn and column (about 48 places, 3,500 instructions each) by rows, height, holes and bumps, and says how many it tried | CPU (the demo thinks between frames), keyboard |
   | BUNKER | a first-person shooter drawn ray by ray: 160 rays a frame through a 32 x 24 map (DDA), textured walls in four shades (one OR a pixel), drones drawn behind nearer walls, 32-bit multiply / divide in software for them. The frame (160 x 80) is built in VM memory and sent as 80 rows, each doubled by BMP_COPY. Gun = 4 sprites, a red palette flash when hit, a map on the panel, frames a second. The demo walks a tour of the level (found by `gen_bunker.py`) and shoots | CPU (about 140,000 instructions a frame), bus: 26 KB a frame, GPU |
   | SHADOW | a 1-bit video (like the shadow-art clips demo makers play on old computers), attached to the program image and read frame by frame with DATA_READ out of flash: each frame is the changed runs, one BMP_FILL each, kept in time with TIME_MS. The built-in clip (54 s, drawn by `gen_video.py`, original tune) can be replaced by any video: `gen_video.py --video FILE` | bus, GPU: runs a frame on the bottom row |
   | VOXEL | flying over an island: for each column 43 steps out along the ray in the height map, near to far, painting whatever rises above what is drawn (the early-90s voxel landscape). Stick / arrows fly, the knob is the speed | CPU (about 200,000 instructions a frame) |
   | PLASMA | the demo-scene plasma: drawn once from four sine waves, then moved by the palette alone (one PALETTE call a frame recolours the whole screen); four schemes | GPU: 2 messages move every pixel |
   | FIRE | the demo-scene fire on an 80 x 61 heat field, 4 x 4 pixels a cell; the letters HZI+ burn | CPU, bus (16 KB a frame) |
   | MATRIX | green code rain on the text layer, 120 single-character messages a frame; type a word and it appears in the rain | bus: many small messages |
   | SPIRO | spirograph curves (hypotrochoids) drawn with SINCOS and BMP_LINE, closing exactly (an exact fraction for the wheel's angle) | CPU knob |
   | FIREWORK | rockets, bursts of 32 sparks, up to 160 sparks with gravity and air, fading; a bang on the I/O board for each | GPU, I/O (sound) |
   | MAZEGEN | a maze carved by a depth-first walk (the stack's depth on screen), then solved by a breadth-first wave (coloured by distance) and the way traced back | CPU, program knob |
   | HANOI | the Towers of Hanoi by a subroutine that calls itself; the open calls are read from the stack pointer (GETSP) and shown as a bar | CPU (recursion) |
   | BITS | for school visitors: eight lamps are the bits of a byte; decimal, hex, binary and the sum of the lit lamps; COUNT (the knob is the speed), FREE (keys 1-8) and QUIZ (make the number); the RGB LED shows the byte | I/O (LED), keyboard |
   | BRICKS | knock out a wall with a ball and a bat; the program knob is the bat, like the first video games' paddles; the CPU plays the demo | knob, sprites |
   | CAVE | one button: hold to climb; one BMP_COPY a frame scrolls the whole cave on the GPU, the program draws one new 2-pixel column | GPU (BMP_COPY of the whole screen), keyboard |
   | JUKEBOX | six old tunes (Grieg, Beethoven, Petzold, Mozart, two folk songs) in two voices, sent once to the I/O board, which plays them by its own clock; the program follows along and draws a piano roll. The Mountain King is sent four times with shorter ticks, so it speeds up | I/O (sound), knob = volume |

   The three games, like SNAKE, play themselves (DEMO) until a key or the stick takes over, keep
   their best score in the save area (flash; the demo's scores don't count), and take keys
   held (KEY_HELD) as well as single presses, for keyboards that can't hold keys. Their models
   are made by `tools/gen_models.py`. How fast the GPU draws them is not known yet: the 3D
   renderer has not run on the board.

   PC tests: `tools/test_hzsim.py` runs each one and checks its screen.
6. **Visitor-proof**: no flash-writing keys in the plus build; the power button turns off only on a
   long press; MENU (Ctrl+Alt+Esc) always brings back the launcher, HALT (Ctrl+Alt+Backspace)
   stops a program to look inside.

## 7. Build order
Each step is tested on the PC first (hzsim, PC tests), then on the boards.
1. Documents (this one, wiring-plus-v1.md).
2. S3 plus build, launcher, NVS saves (hzsim shows the launcher).
3. Module throttles and protocol v5 (SPEED, scaled deadlines), CPU knob, front panel, STEP.
   **Done 2026-12-09.**
4. Keyboard module: firmware (scanner and ghost check tested on the PC), keyboard link, I/O board
   merge. **Done 2026-12-09** (PC test `kbd_keys_tests`; hzsim: `-k` with `\016` MENU, `\017` HALT).
   **Rev 8**: replaced by the Bluetooth keyboard, kept as an option (hzsim: `\002` Ctrl+Alt+Esc,
   `\003` Ctrl+Alt+Backspace).
5. Bus knob: SLOW (hardware clock steps), then VISIBLE (bit-banged SPI, software UARTs), LINK_RATE
   and fallback. **Written 2026-12-09** (PC tests, hzsim `-b`; not run on the boards).
6. Hardware: link bars, knobs, front panel, base plates, hub, 595 strips.
7. Show polish: attract mode, status line, BUS DEMO **written 2026-12-09**; signage: the block
   diagram `docs/hziplus-modules.svg`; HDMI bring-up (needs the boards).

## 8. Checks before the show
- Every existing PC test and both builds (HZI and HZI+) pass. **Done 2026-12-09** (and the PC
  tests asked for here: ghost check, LINK_RATE switch and fallback, NVS saves in hzsim).
- Boards: GPU stress test PASS at 10 MHz **with the link bar fitted**; each knob turned from end to
  end without a link reset; BUS DEMO followed end to end at VISIBLE speed; one hour unattended.

### Board checklist (everything below was written without the boards)
Flash all three boards together (protocol v5 and the new LINK_RATE; with the keyboard module option, all four). Go in this order; each line
says what to look for, and where to look if it doesn't work.
1. **HZI first, then HZI+.** Original builds (`cpu`, `esp32dev`, GPU `build`): the bring-up
   screen, GPU stress test PASS at 10 MHz, I/O keys `i p b l`. The power button: a short press
   shows "Goodbye." and sleeps; a press wakes it (`power.c`; GPIO16 must be an RTC pin). Then the
   plus builds (`cpu_plus`, `esp32dev_plus`, GPU `build-plus`).
2. **Launcher and status line** (no knobs wired: the ADC pins float, so wire the knobs or expect
   odd speeds). The bottom row shows `CPU full GPU ..fps I/O full BUS fast`. Leave it 2 minutes:
   attract mode, any key back.
3. **Bluetooth keyboard**: pair it (I/O console `bt_scan on`); Ctrl+Alt+Backspace halts a program,
   Ctrl+Alt+Esc brings back the list; the I/O strip's keyboard LEDs (connected, report, Shift Ctrl
   Alt). Leave it alone until it sleeps: a key wakes it and it reconnects.
4. **RUN/HALT LED**: blue at the launcher, green running, red after HALT. Nothing: the board is a
   v1.1 (`-DPIN_RGB_LED=38`).
5. **595 strips** one module at a time: the CPU strip counts the PC at a slow CPU knob; the GPU's
   ring bar fills while CUBE3D draws, its activity LEDs flicker; the I/O strip follows the stick.
   An LED that is wrong but steady: check the strip order (chip 0 is wired to the board).
6. **Knobs**: each end to end, no link reset (the S3 console prints resets).
7. **Bus knob, SLOW** (120-239): the console prints `gpu: link SLOW` and `io: link rate SLOW`,
   the I/O board `io: link rate`. Keys and drawing still work, slower.
   Back to 255: FAST again without a reset.
8. **Bus knob, VISIBLE** (0-119): start BUSDEMO at FAST, then turn it down. The link bar LEDs show
   bits; one key takes seconds per link. If a link resets: watch for `back to FAST` (fallback):
   the soft UART's timing (`haltz_esp_uart.c`) or the Pico's SPI
   slave at a few Hz (the GPU prints `the S3 now clocks the link at ...`).
9. **One hour unattended** in attract mode, then the GPU stress test with the link bars fitted.

## 9. Open questions
1. (Answered: the keyboard board is Pico 2 W #2. Rev 8: only with the keyboard module option.)
2. (Answered 2026-12-09: the bus knob is a knob of its own, GPIO2.)
3. (Answered 2026-12-09: both, PC and opcode, through 595s.)
4. Rev 8: MENU and HALT as big buttons of their own on the CPU module (spare S3 pins, GPIO39 / 40),
   for visitors who don't know the key combos? Not decided.
