# Parts list

One complete train as I built it. No prices, because they change.

## Electronics

| Qty | Part |
|---|---|
| 1 | Main board, factory-assembled, plus Pololu G2 24v13 (item 2992), Seeed Studio XIAO ESP32-S3 with antenna, 2 × 2-way and 3 × 4-way screw terminals (5 mm), 2.54 mm pin headers (**2 extra pins for the G2**) |
| 4 | Car board, factory-assembled, each with a Seeed Studio XIAO ESP32-C6, a 2 × 16 and a 1 × 16 pin header. I used a XIAO ESP32-S3 in the tender |
| 2 | Reader board, factory-assembled, each with an ID Innovations ID-12LA |
| 1 | Locomotive: **either** one more Car board with XIAO ESP32-C6 and an Adafruit BME280, **or** the lamp board: XIAO ESP32-S3 with antenna, Pololu D36V6F5 (item 3792), Vishay SB560, 2 × 47 µF (one of them 50 V), 2 × 220 Ω, 1 × 100 Ω, perforated board, Adafruit BME280 |
| 10 | Cree C513A-MSN warm white 5 mm LED: 2 each in locomotive, tender, battery car, boxcar and on the caboose platforms |
| 2 | Red LED, tail lights |
| 4 pcs | Plain warm white 5 V LED strip (mine: PAUTIX, 2700 K), under 0.4 A per car: 2 × 20 LEDs, 2 × 10 LEDs |
| 12 | 125 kHz RFID card, EM4100. Three are enough to stop at one place |

SMD parts: the `-bom-` files in each board's `fab/` folder.

## Power

| Qty | Part |
|---|---|
| 1 | Tenergy 31942, 6S Li-ion, 22.2 V, 2600 mAh |
| 1 pair | Amass XT90-S |
| 2 | Adam Tech SW-T2-4B-A-T1-S-03 toggle switch |
| 1 | Inline holder for ATC fuses, 7.5 A fuses |
| 1 set | GX12 connector, 2 pins |
| 1 | Adafruit 381, DS18B20 waterproof |
| 1 | Green LED, 330 Ω |
| 1 | Mean Well HLG-40H-24A, a cord with a grounded plug, a covered way to join them |
| 1 | Zigbee smart plug (mine: Tuya TS011F) |

## Wire, connectors, tools

| Qty | Part |
|---|---|
| 5 pairs | Molex Micro-Fit 3.0, 6 positions: 43025-0600, 43020-0600, with 24 × 43030-0007 and 24 × 43031-0007, plus spares |
| | Flat 4-wire cable 22 AWG; silicone wire 18, 20, 24 AWG; 2.54 mm Dupont housings and pins; female header for the caps; heat-shrink in black, red, yellow; cable ties; tape |
| 8 | Wire nuts for thin wires: six for three wires, two for two |
| | Ferrules and a crimper for them |
| | Hot glue (caps, cards indoors), strong double-sided tape or glue (weights), nylon standoffs (air sensor), paint for marking plugs |
| | USB-C data cable; a Zigbee receiver if your plug needs one |
| | Self-adhesive velcro and a strap (battery), two-part epoxy (readers), M2.5 standoffs and screws |
| 1 | **Engineer PA-09** crimping tool, for Molex and Dupont. Don't save on this one |
| 1 | Extraction tool for Micro-Fit terminals |
| 1 | Bench supply with current limit, multimeter |

## Rolling stock

| Qty | Part |
|---|---|
| 1 | Bachmann Big Hauler 4-6-0 with replacement chassis 90040, and its tender |
| 4 | Cars: one for the battery, one with a floor that leaves room for the rear reader |
| | 1 oz and ¼ oz wheel weights |
