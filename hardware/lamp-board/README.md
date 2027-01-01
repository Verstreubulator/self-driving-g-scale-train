# Lamp board (hand-wired)

This is what sits in #25 today: two lamps and an air sensor on a small piece of perforated board. **It does not drive the motor.** The motor wires go straight from the Main board to the motor.

If I did it again, I would use one more [Car board](../car-board/README.md) instead. See [Two ways to do it](#two-ways-to-do-it).

![Circuit](../../docs/images/lamp-board-circuit.png)

| Parts side | Solder side |
|---|---|
| ![Parts side](../../docs/images/photo-lamp-board.jpg) | ![Solder side](../../docs/images/photo-lamp-board-back.jpg) |

## Parts and connections

"Position" is the position in the 6-way connector of the [harness](../harness/README.md). The drawing calls it "hole".

| Part | From | To |
|---|---|---|
| C1, 47 µF **50 V** | position 1 (CAR+) | position 4 (GND) |
| Pololu D36V6F5 (item 3792) | VIN to position 1, GND to position 4, SHDN open | VOUT to the anode of the diode |
| Vishay SB560 | VOUT of the regulator | 5V of the XIAO and both lamps |
| C2, 47 µF | 5V | GND |
| Headlight, Cree C513A-MSN | anode to 5 V | cathode through 220 Ω ∥ 100 Ω to D0 (GPIO1), about 19 mA |
| Cab light, Cree C513A-MSN | anode to 5 V | cathode through 220 Ω to D3 (GPIO4), about 8 mA |
| Adafruit BME280 | VIN to **3V3**, GND | SDA to D4 (GPIO5), SCL to D5 (GPIO6), address 0x77 |
| Seeed Studio XIAO ESP32-S3 | | with its antenna plugged in |

The currents are calculated. The pins sink the lamps directly with 20 kHz PWM, so low = on. At "off" the pin is at 3.3 V, and the 1.7 V left across the LED is too little for a white LED to glow. A red one might.

## Before you connect it

- **Nothing protects this board from swapped wires.** Measure first: plus on position 1, ground on position 4.
- The BME280 gets 3.3 V, never 5 V. Its data lines go straight to the ESP32.
- Its ground must not touch the chassis. Mine sits on nylon standoffs at the side of the weight, about half an inch above the motor.

## Two ways to do it

| | Lamp board | Car board |
|---|---|---|
| To build | everything by hand | two pin headers and the XIAO |
| Swapped plus and ground | **not protected** | protected |
| Headlight | about 19 mA, brighter | about 8 mA |
| Firmware | `train25-brgs25-loco.yaml` | `train25-brgs25-loco-car-board.yaml` |
| Status | runs in #25 | **it compiles, and I have never run it in a locomotive** |

Both speak the same protocol and look the same in Home Assistant.

**Car board in the locomotive:**

1. Measure the space: 72 × 32 mm plus the height of the plugs. Nothing may touch the gears. Keep the weights away from the antenna corner.
2. Build and test it as described in its [README](../car-board/README.md), with a XIAO ESP32-C6 and both caps on J1.
3. Power: J1 pin 1 to position 1, pin 2 to position 4 of the locomotive's cable.
4. Headlight on lamp output 0, cab light on output 1, anodes to the +5 V row. The resistors are on the board.
5. BME280 on J1: SDA 8, SCL 9, GND 10, **3V3 11** (not pin 4, that is 5 V).
6. Positions 2 and 5 go to the motor and never touch this board.
7. Set `brain_mac` in `train25-brgs25-loco-car-board.yaml`, and put the MAC address of this board into `loco_mac` in `train25.yaml`. Don't add it to `known_cars` and don't pair it, or the brain will treat it as a car.
