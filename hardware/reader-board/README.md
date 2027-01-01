# Reader board (v3)

24.4 × 35.3 mm, two layers. Two per train: one under the battery car (front reader), one under the caboose (rear reader). It holds an ID Innovations ID-12LA, a 125 kHz reader with its antenna inside, and three small parts.

![Both sides](../../docs/images/photo-reader-boards.jpg)

![Readable schematic](../../docs/images/reader-board-circuit.png)

[Schematic as PDF](readable-schematic/reader-board.pdf) · [KiCad project](kicad/) · [Factory files](fab/) · [Netlist](expected-nets.json)

## Circuit

The supply filter is split between two boards: RF1 (1 Ω) and L1 (22 µH) on the Car board, then the cable, then R5 (1 Ω), C1 (47 µF) and C2 (1 µF) right at the reader. In my first tests, capacitors at the reader made a big difference. At the other end of the cable they do not do the job.

Calculated, not measured, with about 30 µF left of C1 at 5 V: the filter is overdamped (Q about 0.4 to 0.5), its corner is near 6 kHz, and it attenuates about 50 dB at 125 kHz. Without R5 the supply could overshoot above the reader's 5.5 V limit when it is plugged in live.

The ID-12LA runs at 5 V for the most range. FS is tied to ground, so it sends ASCII at 9600 baud on D0. TIR goes high while a card is in range. Both signals leave as 0 to 5 V; the dividers are on the Car board, so **don't add another one here**.

| Reader board | J1 on the Car board |
|---|---|
| 1, 5V | 13, R5V |
| 2, GND | 14, GND |
| 3, D0 | 15, D0 |
| 4, TIR | 16, TIR |

J1 (four wire holes) and J3 (2.54 mm header) carry the same signals. Use one of them.

![Side with the parts, faces the track](../../docs/images/reader-board-parts-side.png)

![Other side, faces the car](../../docs/images/reader-board-other-side.png)

## Build

1. Solder the ID-12LA to the side with the three small parts, and cut its pins flush on the other side. This is permanent.
2. Solder a 4-wire cable (24 AWG) into J1, in from the reader's side and soldered on the other. Or use J3 with a header and a plug.
3. Check the order of the wires with a meter. I once swapped 5V and GND. The reader survived, but don't count on it.
4. Test it with a card before you mount it: "Front reader tag" in Home Assistant, once its car is paired.
5. Mount it under the floor with the reader facing the track. There are no screw holes: two-part epoxy or a strap. Hot glue gets soft in the sun.

**Where to put it.** The reader should sit about flush with the underside of the car. Keep metal, also the weights, at least 2 inches (5 cm) away. My rear reader sits higher, and it misses more cards at the fastest speeds than the front one: 146 against 81 misses in about 5,850 passes each (see [data](../../data/README.md)). I suspect the height, but I have not tested that. Tape it on and roll the car over a card before you glue. Measure how far the front reader is from the nose of the locomotive; the cruise control needs it (`turn_point_ft`).

![Reader under the battery car](../../docs/images/photo-reader-under-car.jpg)
