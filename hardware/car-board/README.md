# Car board (v3)

72 × 32 mm, two layers. One in every car with lights. It drives lamps and a light strip, and passes card numbers from a reader to the brain. It decides nothing about movement.

![A finished Car board](../../docs/images/photo-car-board.jpg)

![Readable schematic](../../docs/images/car-board-circuit.png)

[Schematic as PDF](readable-schematic/car-board.pdf) · [KiCad project](kicad/) · [Factory files](fab/) · [Netlist](expected-nets.json)

## Circuit

**Power.** Train line (16 to 25 V) → D1 (SS210, reverse polarity) → U1, an LMR16006 (up to 0.6 A): V<sub>OUT</sub> = 0.765 V × (1 + R10/R11) = 5.05 V, 700 kHz. R12/R13 (100 kΩ / 10 kΩ) hold U1 off until the line reaches about 13.7 V (11.5 to 15.1 V with tolerances), and it drops out about 0.3 V lower. Without that, all cars would start while the Main board is still powering up, and a long train would draw one big surge. D2 keeps USB from feeding the 5 V rail. C5 (1000 µF) is the bulk capacitor for the lamps.

**Lamps.** U3 is a PCA9685 at 3.3 V, address 0x40, 1 kHz, sixteen outputs with 220 Ω each. Lamps connect between the +5 V row and an output, so **low = on**. The firmware switches the PCA9685 to open drain. With its default totem-pole outputs, "off" means 3.3 V, which leaves 1.7 V across a lamp, and that made my red tail lights glow faintly.

**Light strip.** Q1 (AO3400A) switches the low side of a plain 5 V strip with 23 kHz PWM. U5 (SN74AHCT125) shifts the data line for addressable LEDs to 5 V. That output works in the firmware, but I have no such strip in this train.

**Reader supply.** RF1 (1 Ω) and L1 (22 µH) feed R5V, and the capacitors sit on the Reader board. RD1/RD2 (2.2 kΩ / 3.9 kΩ) and RD3/RD4 (2.2 kΩ / 8.2 kΩ) divide the reader's 5 V signals to about 3.2 V (D0) and 3.0 V (TIR). RD4 is larger because the ID-12LA has about 3.3 kΩ inside on TIR.

**Line voltage.** R8/R9 (100 kΩ / 10 kΩ) to D0. It is measured after D1, so it reads about 0.4 V low.

## Pins of the XIAO

| Pin | ESP32-C6 | ESP32-S3 | Use |
|---|---|---|---|
| D0 | GPIO0 | GPIO1 | Line voltage, ADC |
| D1 | GPIO1 | GPIO2 | Plain strip, PWM to Q1 |
| D2 | GPIO2 | GPIO3 | Addressable strip data to U5 |
| D4, D5 | GPIO22, 23 | GPIO5, 6 | I²C: PCA9685 and J1 |
| D6 | GPIO16 | GPIO43 | Spare, on J1 pin 12 (boot log) |
| D7 | GPIO17 | GPIO44 | Reader D0, UART 9600 |
| D8 | GPIO19 | GPIO7 | Reader TIR, interrupt |
| D3, D9, D10 | | | Not connected |

The ESP32-C6 is the standard. It has a built-in antenna, chosen in `car-chip-c6.yaml`. The ESP32-S3 fits the same footprint but needs its u.FL antenna and `car-chip-s3.yaml`; I use one in the tender. Keep metal away from the antenna corner.

## J1, 16 pins

| Pin | Name | Use |
|---|---|---|
| 1, 2 | CAR, GND | Train line in |
| 3 | GND | **Cap it** |
| 4 | +5V | Strip plus |
| 5 | DAT | Addressable strip data |
| 6 | LOW | Plain strip minus |
| 7 | GND | |
| 8, 9, 10, 11 | SDA, SCL, GND, 3V3 | I²C, 3.3 V only |
| 12 | TX | Spare. **Cap it** |
| 13, 14, 15, 16 | R5V, GND, D0, TIR | Reader board |

**With the lamp pins at the top, pin 1 is at the lower left.** Pin 16 is at the end next to the XIAO.

> **This is the weakest point of the design.** A plug that sits one or two pins off can put the battery voltage on ground or on the 5 V rail. Two pins off destroys the board, and a capacitor can burst. The power plug also fits on the lamp header, where it destroys the board too. Put a cap (a short piece of female header) on every unused pin, glue the caps on pins 3 and 12, and mark one end of every plug. If you change the board, start here: a keyed connector for the power would fix it.

## J2, lamps

Two rows of 16: one row is +5 V, the other outputs 0 to 15. Long leg (anode) to +5 V, short leg to the output. About 8 mA for a white LED.

| Car | Outputs 0 and 1 | Outputs 2 and 3 | Strip |
|---|---|---|---|
| Tender | front and rear lamp | | |
| Battery car | front and rear lamp | | 20 warm white LEDs |
| Boxcar | one lamp at each end | | 20 warm white LEDs |
| Caboose | left and right tail light | front and rear platform light | 2 × 10 warm white LEDs |

On the last car, outputs 0 and 1 are always the tail lights. The firmware treats them separately.

**Current budget.** The firmware keeps lamps plus strip of one car under 450 mA (`lights_budget_ma`): 0.6 A minus about 0.15 A for the electronics. It calculates, it doesn't measure. Tell it which outputs are used (`lamps_fitted`, a bit mask) and what your strip draws at full brightness (`strip_full_ma`). My strips of 20 LEDs draw 0.38 A. Yours must stay below 0.4 A.

## Assembly

Placement preview (top view, lamp header at the top):

| Part | Correct looks like |
|---|---|
| U1 | dot at the top left |
| Q1 | one pin on the right, two on the left |
| U5 | dot at the bottom left |
| U3 | dot at the top right |
| D1, D2 | band on the left |
| D3 | band at the top |
| C1 | plus at the bottom |
| C5 | plus on the left |

Solder by hand: J2 (2 × 16, **long pins up**), J1 (1 × 16), and the XIAO after the 5 V test. Plugs are 2.54 mm Dupont housings with female pins, 22 or 24 AWG: 2-way for power, 4-way for strip and reader, 2-way for each lamp.

![Top side, XIAO not drawn](../../docs/images/car-board-top.png)

Copper layers: [front](../../docs/images/car-board-front-copper.png), [back, seen through the board](../../docs/images/car-board-back-copper.png).

## Bring-up

1. Caps on J1 pins 3 and 12. Before the XIAO goes on: bench supply on CAR and GND, 16 to 18 V, limit 0.5 A.
2. +5 V row to ground: 4.85 to 5.25 V. Mine reads 5.01 V.
3. Turn the supply down slowly. The 5 V rail switches off somewhere between 11 and 15 V. That is R12/R13 working.
4. Disconnect the supply and solder on the XIAO that you have already flashed. Connect the supply again. All lamps flash for about a second at power-up. I kept that on purpose: no flash means no power.
5. The lamps obey the brain only after the car is [paired](../../docs/installation.md#pairing).
