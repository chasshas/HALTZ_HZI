# HZI+ wiring v1 (provisional)

Status: draft, rev 4, 2026-12-10. Goes with hziplus-v1.md.
Rev 4: HZI+ uses a Bluetooth keyboard (hziplus-v1.md rev 8). The keyboard module, its link bar,
matrix LEDs and loose keys are an option now (marked "module option" below); without them ESP32
GPIO13, GPIO4 and GPIO27 are free and Pico 2 W #2 is the debug probe again. 82 LEDs in all.
Rev 3: the CPU module's "waiting for the GPU" LED on S3 GPIO7 (108 LEDs in all).
Rev 2: module LEDs through 74HC595 chains (CPU 24, GPU 16, I/O 16); the front panel moves
from 8 pins to a chain on GPIO4-6; more LEDs straight on wires (buzzers, stick button, loose
keys, power, the chains' own wires). Everything in wiring-v1.md still holds
(ground rules, pins to avoid, wiring 2 for the GPU) except the RC522, which HZI+ doesn't use.
Pico pins are given as GPx (physical pin number).

## Ground rules added for HZI+
1. LEDs on link wires are always **in parallel** with the wire (wire -> resistor -> LED -> GND, or
   3V3 -> resistor -> LED -> wire), never in series in the wire.
2. Use red, orange, yellow or green LEDs (forward voltage 2.2 V or less). Blue and white LEDs need
   about 3 V and stay dim or dark on 3.3 V signals.
3. One 1 k resistor per LED (about 1.5 mA). Never leave the resistor out.
4. No LEDs on: analog wires (stick, knobs), the HDMI cable, the TFT wires.
5. After fitting a link bar, run the GPU stress test at 10 MHz (bring-up key on the S3 console)
   before anything else. If it fails, change the resistors on that bar to 2.2 k and test again.

## The two LED circuits
| Circuit | Wiring | Lights when | Used for |
|---|---|---|---|
| A, "lit = 1" | signal -> 1 k -> LED anode; LED cathode -> GND | the wire is HIGH | data and clock wires, BUSY, 595 outputs, buzzers |
| B, "lit = active" | 3V3 -> 1 k -> LED anode; LED cathode -> signal | the wire is LOW | active-low control wires: CS, reset lines, key matrix |
Signage rule for visitors: **data LEDs: lit = 1. Control LEDs: lit = active.**

Reset lines are open-drain with a pull-up (S3 -> Pico RUN, S3 -> ESP32 EN, and with the keyboard
module option ESP32 -> keyboard Pico RUN). They must use circuit B. Circuit A there would pull the line down through the LED and can
hold the board in reset.

## Module LEDs: 74HC595 chains
Rule of thumb: **a signal on a wire gets its LED on the wire; a value inside a chip goes out
through a 595.** The PC, the GPU's receive ring or a held Shift on the Bluetooth keyboard are on no wire, so each
module shifts them out to a chain of 74HC595s on three pins. The bit meanings are in one place,
`shared/haltz_proto/include/haltz/leds_plus.h` (firmware, hzsim and the labels use it).
- Chain: the board's SER pin -> 595 #0 SER (pin 14); #0 QH' (pin 9) -> #1 SER, and so on.
  SRCLK (pin 11) and RCLK (pin 12) of every chip joined to the board's two pins.
- OE (pin 13) to GND, MR (pin 10) to 3V3, VCC (pin 16) to 3V3, GND (pin 8) to GND, a 100 nF
  capacitor across VCC-GND at every chip.
- Outputs QA..QH (pins 15, 1-7) each -> 1 k -> LED -> GND (circuit A). QA is the first LED of
  the strip (bit 0). A 595 is good for about 70 mA in all: 8 LEDs at 1.5 mA is far below.
- The three chain wires may get an LED each too (circuit A): at full speed they glow, slowed
  down they flicker with every update.

| Module | Board pins (SER, SRCLK, RCLK) | Chips | Chip 0 | Chip 1 | Chip 2 |
|---|---|---|---|---|---|
| CPU | S3 GPIO4, 5, 6 | 3 | PC bits 0-7 | PC bits 8-15 | opcode at PC |
| GPU | Pico #1 GP2, GP3, GP27 | 2 | receive ring fill (bar of 8) | activity: text, tile, sprite, bitmap, 3D, PRESENT, BUSY, held by the knob | |
| I/O | ESP32 GPIO14, 22, 23 | 2 | stick up, down, left, right, stick button, key held, knob turning, Bluetooth | voice A, voice B, CPU link, keyboard connected, key report, Shift, Ctrl, Alt held (module option: keyboard link, KB_KEYS, sticky Shift, Ctrl, Fn) | |
Short events (a command, a PRESENT, a key report) stay lit 80 ms so the eye sees them.
GP27 on Pico #1 was the optional HDMI hot-plug input: HZI+ uses it for the chain instead.

## More LEDs straight on wires
| Wire | Circuit | Note |
|---|---|---|
| Buzzer A (ESP32 GPIO25), buzzer B (GPIO26) | A | the PWM makes it glow while the voice sounds |
| Stick button (ESP32 GPIO32) | B | active low, pull-up |
| Loose keys (keyboard GP18-22, GP27), module option only | B | lit while pressed |
| 3V3 of every module (CPU, GPU, I/O) | 3V3 -> 1 k -> LED -> GND | power on |
| The 595 chain wires (SER, SRCLK, RCLK) of every module | A | |
Not on: analog wires, HDMI, TFT (rule 4 above).

## Link bars
### GPU link (S3 <-> Pico #1), 7 LEDs
| Wire | Circuit | Note |
|---|---|---|
| SCK | A | mode 3: idle HIGH, so lit when idle |
| MOSI | A | |
| MISO | A | |
| CS | B | lit while a transaction runs |
| BUSY | A | lit while the GPU can't take more |
| FRAME | A | the pulse is 2 us: the plus build stretches it to 8 ms (the S3 counts rising edges, `gpu.c`; 8 ms stays under one 60 Hz frame) |
| RESET (Pico RUN) | B | |

### I/O link (S3 <-> ESP32), 3 LEDs
| Wire | Circuit | Note |
|---|---|---|
| S3 TX (GPIO17) -> ESP32 RX2 (GPIO16) | A | UART idles HIGH: lit when idle, the 0 bits blink it off |
| ESP32 TX2 (GPIO17) -> S3 RX (GPIO18) | A | |
| EN (S3 GPIO8) | B | |

### Keyboard link (keyboard Pico <-> ESP32), 3 LEDs, module option only
The Bluetooth keyboard has no wire: its keys show on the I/O strip (keyboard connected, key report).
| Wire | Circuit |
|---|---|
| keyboard TX -> ESP32 RX1 | A |
| ESP32 TX1 -> keyboard RX | A |
| keyboard RUN | B |

## CPU module (ESP32-S3)
The RC522's pins (GPIO4-7, 15) are free in the plus build. They can't be used for both.
| Part | S3 pin | Note |
|---|---|---|
| CPU knob wiper | GPIO1 | ADC1 channel 0; knob ends on 3V3 and GND |
| Bus knob wiper | GPIO2 | ADC1 channel 1; knob ends on 3V3 and GND |
| Front panel chain SER, SRCLK, RCLK | GPIO4, 5, 6 | three 595s: PC (16) and opcode (8), section "Module LEDs" |
| STEP button | GPIO41 | to GND, internal pull-up |
| "Waiting for the GPU" LED | GPIO7 | -> 1 k -> LED -> GND (circuit A); lit while the VM is held up by the GPU (the last PRESENT's FRAME, a vsync, BUSY); its glow is the share of time the CPU waits (`panel_gpu_wait()`) |
| RUN/HALT | on-board RGB LED | no wiring; GPIO48 (DevKitC-1 v1.0) or GPIO38 (v1.1: build with `-DPIN_RGB_LED=38`) |
| spare | GPIO15, 47, 39, 40, 42 | | |
Unchanged: power button GPIO16, GPU link, I/O link (wiring-v1.md stages 1, 3, 4).

## GPU module (Pico 2 W #1, wiring 2)
| Part | Pico #1 pin |
|---|---|
| GPU knob wiper | GP28, pin 34 (ADC2); read by the plus build (`-DHALTZ_PLUS=ON`) |
| GPU knob ends | 3V3(OUT) pin 36, AGND pin 33 |
| LED chain SER, SRCLK, RCLK | GP2 pin 4, GP3 pin 5, GP27 pin 32 (two 595s) |

## I/O module (ESP32 DevKit V1)
| Part | ESP32 pin | Note |
|---|---|---|
| I/O knob wiper | GPIO39 (VN) | ADC1 channel 3, input only; ends on 3V3 and GND; read by env `esp32dev_plus` |
| keyboard link RX1 | GPIO13 | module option only: from keyboard TX |
| keyboard link TX1 | GPIO4 | module option only: to keyboard RX |
| keyboard reset | GPIO27 | module option only: open-drain, to keyboard Pico RUN |
| LED chain SER, SRCLK, RCLK | GPIO14, 22, 23 | two 595s; GPIO14 wiggles at boot, the latch keeps the LEDs still |
Spare after this: GPIO33, and GPIO13, 4, 27 without the keyboard module. The original knob
(GPIO36) stays. The Bluetooth keyboard needs no wiring: pair it from the I/O console (`bt_scan on`).

## Keyboard module (Pico 2 W #2), module option only
Not built for HZI+ since rev 4 (hziplus-v1.md rev 8): kept here for the option (env
`esp32dev_plus_kbd` and `haltz_kbd.uf2`).
| Part | Pico #2 pins |
|---|---|
| UART0 TX -> ESP32 GPIO13 | GP0, pin 1 |
| UART0 RX <- ESP32 GPIO4 | GP1, pin 2 |
| Columns C0..C11 | GP2..GP13 (pins 4, 5, 6, 7, 9, 10, 11, 12, 14, 15, 16, 17) |
| Rows R0..R3 | GP14..GP17 (pins 19, 20, 21, 22) |
| Shift, Ctrl, Fn, Space, MENU | GP18, GP19, GP20, GP21, GP22 (pins 24, 25, 26, 27, 29) |
| HALT | GP27, pin 32 |
| Scan knob wiper | GP26, pin 31 (ADC0); ends on 3V3(OUT) pin 36 and AGND pin 33 |
| RUN <- ESP32 GPIO27 | RUN, pin 30 |
| GND -> ESP32 GND | pin 3 |
Spare: GP28.
- Pads: C0-C3 = membrane pad, C4-C7 = tact pad 1, C8-C11 = tact pad 2. Row pin n of every pad goes
  to Rn (join them on the base plate).
- Each pad's 8-pin connector: on most pads pins 1-4 are the rows and 5-8 the columns, but check
  with a multimeter (press one key, find the two pins that close) before wiring.
- Loose keys: one leg to the GPIO, the other to GND; internal pull-ups; a circuit B LED on each.
  Their sticky state (tapped, waiting for the next key) is inside the Pico: it goes to the I/O
  board in KB_STATUS and lights the I/O module's Shift / Ctrl / Fn LEDs.
- Matrix LEDs (16, circuit B): on every column (lit = the column being scanned) and every row (lit =
  a key on that row is pressed in the column being scanned).

## LED count
| Group | LEDs |
|---|---|
| Link bars: GPU 7, I/O 3 | 10 |
| 595 chains: CPU 24, GPU 16, I/O 16 | 56 |
| On wires: buzzers 2, stick button 1, power 3, chain wires 9 | 15 |
| CPU module: waiting for the GPU (GPIO7) | 1 |
| **All** | **82** LEDs, 82 resistors (1 k), seven 74HC595s |
With the keyboard module option: + keyboard link bar 3, matrix 16, loose keys 6, its power LED 1
= **108**.

## Open questions
- (Answered 2026-12-09: the keyboard board is Pico 2 W #2, as in the table above. Rev 4: only for
  the module option; HZI+ uses a Bluetooth keyboard.)
