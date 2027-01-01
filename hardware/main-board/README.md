# Main board (v3)

92 × 60 mm, two layers. One per train. It carries the brain (XIAO ESP32-S3), the motor driver, the battery and motor monitors, the charge path and the 5 V supply.

![The assembled Main board](../../docs/images/photo-main-board.jpg)

![Readable schematic](../../docs/images/main-board-circuit.png)

[Schematic as PDF](readable-schematic/main-board.pdf) · [KiCad project](kicad/) · [Factory files](fab/) · [Netlist](expected-nets.json)

## Power path

```mermaid
flowchart LR
  PACK["PACK + (after fuse and battery switch)"] --> U3["U3 INA260 #1<br/>0x40, whole battery current"]
  U3 --> PL(("POWER_LINE"))
  CHG["CHG +"] --> D1["D1 MBR10U60"] --> PL
  PL --> Q1["Q1 IRF4905S<br/>high-side switch"] --> TL(("TRAIN_LINE"))
  TL --> U4["U4 INA260 #2<br/>0x41, motor driver supply"] --> G2["U5 Pololu G2 24v13"] --> M["Motor"]
  TL --> F2["F2 polyfuse 2.5 A"] --> CAR["CAR terminals, to the cars"]
  TL --> U1["U1 LMR16030<br/>4.95 V"] --> D2["D2 SS34"] --> X["U2 XIAO ESP32-S3"]
```

**Q1, the power switch.** The main switch on the car only pulls the gate down through R2. R1 and R2 (2.2 kΩ each) halve the battery voltage, so V<sub>GS</sub> is about −12 V at most. C3 (47 µF, gate to source) and C1/C2 (2 × 10 µF, gate to drain) make Q1 turn on slowly, so the empty capacitors in all the cars don't draw one surge. ZD1 (12 V) clamps the gate. Closing the battery switch can blink the train on for a moment, even with the main switch off, so close it with everything plugged in and your hands off the wires.

**Charging.** Current from CHG goes through D1, then backward through U3 into the battery. The battery can never feed the socket. D1 is upstream of Q1, so the battery would charge with the main switch off as well, but then nothing watches it. Because D1 hides the battery, the charger has to start without sensing one.

**Monitoring.** U3 sees everything that goes in and out of the battery (positive = discharging, negative = charging). U4 sees only the supply of the motor driver. Its ALERT output is a hardware over-current flag on D8.

**Motor driver.** A Pololu G2 24v13 module on headers. R5 (15 kΩ from VREF to GND) lowers its current limit from the module's default to about 3.6 A. That value is calculated and has never been measured; expect 3 to 4 A. While the driver limits, it chops, so the real duty cycle is lower than the commanded one. That matters for the stall detection, see [control.md](../../docs/control.md#stall-detection). PWM is 23 kHz: above hearing, and its harmonics (115 and 138 kHz) stay clear of the readers' 125 kHz.

**5 V.** U1 is an LMR16030: V<sub>OUT</sub> = 0.75 V × (1 + R28/R29) = 0.75 × (1 + 56/10) = 4.95 V. R27 (47 kΩ) sets about 526 kHz, C18 (10 nF) 2.5 ms of soft start. D2 keeps USB from feeding the 5 V rail.

**Train line.** F2 is a resettable 2.5 A fuse. It protects the cables between the cars against a slow overload. A hard short usually trips the battery's own protection first, and the whole train goes dark.

**Clamps.** ZR1 (POWER_LINE), ZR2 (TRAIN_LINE) and ZR3 (motor feed) are P6SMB30A. C4 and C8 (2 × 680 µF) plus C14/C15 sit at the motor driver. The firmware also holds the duty cycle when the motor feed goes above 27 V while braking.

**Not protected:** reversed battery polarity. The fuse would blow, but the board may already be dead.

## Pins of the XIAO ESP32-S3

| Pin | GPIO | Net | Use |
|---|---|---|---|
| D0 | 1 | IO1 | Power light on J12, through your own 330 Ω |
| D1 | 2 | PWM_IO | Motor driver PWM, 23 kHz, through R13 1 kΩ; R4 10 kΩ pulls it down |
| D2 | 3 | DIR | Motor driver direction (strapping pin, harmless here) |
| D3 | 4 | SLP | Motor driver sleep, high = awake. The dead-man timer pulls it low |
| D4, D5 | 5, 6 | SDA, SCL | I²C 400 kHz, 4.7 kΩ pull-ups: INA260 at 0x40 and 0x41, and J11 |
| D6 | 43 | IO43 | Spare, on J12. The chip prints its boot log here |
| D7 | 44 | FLT | Motor driver fault, 10 kΩ pull-up, interrupt |
| D8 | 7 | ALERT2 | INA260 #2 ALERT, uses the chip's internal pull-up |
| D9 | 8 | DQ_IO | DS18B20, 4.7 kΩ pull-up, 220 Ω in series |
| D10 | 9 | STOP_IO | Stop sensor input, 10 kΩ pull-up, 220 Ω + 10 nF filter, interrupt. Nothing connected on my train |

The board uses only the 14 edge pins. A XIAO ESP32-S3 has no built-in antenna, so plug in the u.FL one.

## Connectors

**Terminals along the top edge, left to right, board seen from the top:**

| Position | Printed | Connects to |
|---|---|---|
| 1, 2 | MOTOR B | Position 5 of the front connector |
| 3, 4 | MOTOR A | Position 2 of the front connector |
| 5 to 8 | CAR | Position 1 of the front and of the rear connector |
| 9 to 12 | GND | Position 4 of the front and of the rear connector |

(The pin numbers in the schematic count the other way.) **A motor wire in a CAR terminal puts the full battery voltage on the motor, and the firmware cannot stop it.** Mark the wires before you connect them; see [harness](../harness/README.md).

**Left edge, top to bottom:** PACK, CHG (screw terminals), LED1 and BTN (wire holes; BTN is the right-hand pair, farther from the edge). On PACK and CHG, **minus is the upper hole and plus the lower one**. The names are printed on the back. Don't mix up PACK and CHG: the charging socket would carry the battery voltage.

**Right edge,** from top to bottom, pin 1 on top of each:

| Header | Pins |
|---|---|
| J7, STOP | 1 3V3 · 2 STOP · 3 GND |
| J5, DS18B20 | 1 3V3 · 2 DQ · 3 GND |
| J11, I2C | 1 SDA · 2 SCL · 3 GND · 4 3V3 |
| J12, SPARE | 1 3V3 · 2 GND · 3 D0 · 4 D6 |

**Power light.** Mine is on J12: cathode to GND, anode through an external 330 Ω to D0. The firmware turns it off while driving and blinks it while charging. LED1 (J18, with its resistor R23 on the board) hangs on TRAIN_LINE and is on whenever the main switch is on, and nothing can switch it. I leave it empty, because its glow lit up the moving train from the inside.

## Assembly

The factory places all SMD parts. What to compare in the placement preview (top view, the long row of screw terminals at the top):

| Part | Correct looks like |
|---|---|
| U3 | lies flat, dot at the bottom left |
| U4 | stands upright, dot at the top left |
| U1 | dot at the top left |
| Q1 | two small pins on the left, the large tab on the right |
| D1 | the large tab at the top |
| D2 | band at the bottom |
| D3 | band on the right |
| ZD1, ZR1 | band on the left |
| ZR2 | band at the bottom |
| ZR3 | band on the right |
| C3, C4, C8 | plus on the left |
| C6 | plus at the bottom |

Then solder by hand, lowest parts first:

| Step | Part | Notes |
|---|---|---|
| 1 | Two wires for the main switch into BTN; pin headers for DS18B20, STOP, I2C and SPARE | LED1 is right beside BTN. Leave LED1 empty. STOP and I2C are optional |
| 2 | Pololu G2 24v13 (item 2992) on pin headers | Parts facing up, VIN at the upper left. Every name on the module must match the name printed on the board. It ships with **16 pins but needs 18**: add a 2-pin header at GND and VREF, the lower right corner. Without it the current limit has no effect |
| 3 | 2 × 2-way screw terminal, 5 mm: PACK, CHG | Openings face outward |
| 4 | 3 × 4-way screw terminal, 5 mm: MOTOR, CAR LINE, GROUND | The same |
| 5 | XIAO ESP32-S3 on its headers | Only after bring-up step 4. USB socket over the "USB-C" mark. Keep the plastic spacer of the headers, don't solder it flat |

![Top side](../../docs/images/main-board-top.png)

Not drawn above: the motor driver, the XIAO, and five parts that the factory does place (C4, C8, F2, L1, U1). Copper layers: [front](../../docs/images/main-board-front-copper.png), [back, seen through the board](../../docs/images/main-board-back-copper.png).

## Bring-up

1. Look for solder bridges. Check both ends of R5 (the small part just right of the 2-pin header): the lower end must have continuity to VREF, the upper end to the GND pin next to it and to a GND terminal. If not, the current limit is not set.
2. Bench supply, 24 V, limit 0.3 A, on PACK + and −. Main switch open: almost no current.
3. Close the main switch. The current may touch the limit for a moment, then drops to a few milliamps.
4. Measure the 5 V rail at C20 to C23 (row of four small capacitors left of the XIAO, plus at their lower end): 4.85 to 5.05 V. Mine reads 4.93 V.
5. **Disconnect the bench supply** (the main switch alone leaves the battery side live), wait 30 seconds, and solder on the XIAO that you have [already flashed](../../docs/installation.md#first-time). If you still have to flash it, do that over USB with the supply disconnected. Then connect the supply again. With firmware running, my board draws 0.030 to 0.032 A at 24 V.
6. Press Run without anything else connected: stop code 3 without the Home Assistant heartbeat, or 8 without the temperature sensor. Both are correct.

I had the XIAO soldered on before step 2. That worked, but a mistake would have cost me the module.

**Always:** switch the train off before you plug USB into any board. Test braking and moving trains on the battery and not on a bench supply, because a slowing motor pushes energy back and a bench supply can't sink it.

## Known limits

- No reverse polarity protection on PACK.
- LED1 can't be switched by the firmware.
- No CAN transceiver. The pins are not brought out for one either.
- The firmware assumes a 6S pack: below 15 V it ignores the battery reading for scaling, and the regeneration limit is fixed at 27 V.
