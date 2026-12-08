# HZI+ wiring v1 (provisional)

Status: draft, rev 1, 2026-12-09. Goes with hziplus-v1.md. Everything in wiring-v1.md still holds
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
| A, "lit = 1" | signal -> 1 k -> LED anode; LED cathode -> GND | the wire is HIGH | data and clock wires, BUSY, front panel |
| B, "lit = active" | 3V3 -> 1 k -> LED anode; LED cathode -> signal | the wire is LOW | active-low control wires: CS, reset lines, key matrix |
Signage rule for visitors: **data LEDs: lit = 1. Control LEDs: lit = active.**

Reset lines are open-drain with a pull-up (S3 -> Pico RUN, S3 -> ESP32 EN, ESP32 -> keyboard Pico
RUN). They must use circuit B. Circuit A there would pull the line down through the LED and can
hold the board in reset.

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

### Keyboard link (keyboard Pico <-> ESP32), 3 LEDs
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
| Front panel bit 0..7 | GPIO4, 5, 6, 7, 15, 47, 39, 40 | circuit A each |
| STEP button | GPIO41 | to GND, internal pull-up |
| RUN/HALT | on-board RGB LED | no wiring |
| spare | GPIO42 | |
Unchanged: power button GPIO16, GPU link, I/O link (wiring-v1.md stages 1, 3, 4).

## GPU module (Pico 2 W #1, wiring 2)
| Part | Pico #1 pin |
|---|---|
| GPU knob wiper | GP28, pin 34 (ADC2) |
| GPU knob ends | 3V3(OUT) pin 36, AGND pin 33 |
GP2, GP3 and GP27 stay spare (GP27 is the optional HDMI hot-plug input).

## I/O module (ESP32 DevKit V1)
| Part | ESP32 pin | Note |
|---|---|---|
| I/O knob wiper | GPIO39 (VN) | ADC1 channel 3, input only; ends on 3V3 and GND |
| keyboard link RX1 | GPIO13 | from keyboard TX |
| keyboard link TX1 | GPIO4 | to keyboard RX |
| keyboard reset | GPIO27 | open-drain, to keyboard Pico RUN |
Spare after this: GPIO14, 22, 23, 33. The original knob (GPIO36) stays.

## Keyboard module (Pico 2 W #2, recommended board)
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
- Loose keys: one leg to the GPIO, the other to GND; internal pull-ups; circuit B LED optional.
- Matrix LEDs (16, circuit B): on every column (lit = the column being scanned) and every row (lit =
  a key on that row is pressed in the column being scanned).

## LED count
GPU link 7, I/O link 3, keyboard link 3, matrix 16, front panel 8: 37 LEDs and 37 resistors (1 k),
plus the loose-key LEDs if wanted.

## Open questions
- Keyboard board (hziplus-v1.md open question 1). With the Arduino UNO the table above changes, and
  its 5 V TX needs a 1 k / 2 k divider into ESP32 GPIO13.
