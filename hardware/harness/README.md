# Harness

One connector everywhere: Molex Micro-Fit 3.0, 6 positions. Every position has the same meaning in every connector, so a correctly crimped cable can't connect power to anything but power.

![Connector positions and wires per car](../../docs/images/harness.png)

| Position | Signal | Runs through |
|---|---|---|
| 1 | Train line + (battery voltage, switched and fused) | every car |
| 4 | Ground | every car |
| 2 | Motor A | battery car front, tender, locomotive |
| 5 | Motor B | battery car front, tender, locomotive |
| 3 | CAN H, **not connected to anything** | the whole train, locomotive to caboose |
| 6 | CAN L, **not connected to anything** | the whole train, locomotive to caboose |

## Parts

| Part | Molex |
|---|---|
| Socket housing (receptacle) | 43025-0600 |
| Plug housing | 43020-0600 |
| Female terminal, for the socket | 43030-0007, tin, 20-24 AWG |
| Male terminal, for the plug | 43031-0007, tin, 20-24 AWG |

For six vehicles: 5 connector pairs, 24 male and 24 female terminals, plus spares. I ruined almost half of mine with the wrong tools, so buy about 50 of each.

## Rules

- **The socket is always on the side that has power**, so an unplugged live end never shows bare pins. Behind the battery car, each car has the plug at its front and the socket at its rear. Ahead of the battery car (tender, locomotive) it is the other way around.
- **Between the cars:** flat 4-wire cable, 22 AWG, all black with one striped edge. Stripe = 1, then 4, 3, 6.
- **Battery car to locomotive:** six wires. I used 18 AWG for the motor, which I don't recommend, because the terminals are made for 20 to 24 AWG. Use 20 AWG and crimp a few test pieces first.
- **Tender and boxcar:** cut only 1 and 4, and join three ends each (previous car, next car, J1 of the Car board) with a wire nut made for thin wires. Everything else passes through. Tank car: everything passes through.
- **Battery car:** the Car board taps the two wires from the Main board to the rear connector.
- **Caboose:** the end of the line. 1 and 4 go to the Car board.
- CAN wires: insulate both ends with heat-shrink. If you will never want CAN, leave positions 3 and 6 empty.
- Ferrules on everything that goes into a screw terminal.
- Mark all wires at position 1 red and at 2 and 5 yellow at both ends, **before** you connect the Main board, and check each one with a meter from the connector position to the loose end. If the train drives the wrong way later, swap the two motor wires. A motor wire in a CAR terminal puts the full battery voltage on the motor, with no way for the firmware to stop it.
- Length: push the train by hand through the tightest curve before you cut anything. The cable must never pull tight, and never hang down to the couplers or the rails. Tie the cable down inside each car, so that a pull never reaches the terminals.
- Plug and unplug only with the main switch off.

## Crimping

I ended up with an **Engineer PA-09**, for both the Molex and the 2.54 mm Dupont pins. Each pin needs two crimps: first the small wings around the bare copper (electrical), then the wings at the end around the insulation (mechanical). For the Molex terminals with 22 AWG I use the position marked 1.6 for both. The tool's own chart lists only 22 and 24 AWG for these terminals, so try 20 AWG on spare pins. For Dupont pins, find the position that fits yours.

Pull on every wire, then measure every cable end to end, and check for shorts between positions.

![Connectors and pins](../../docs/images/photo-connectors.jpg)

## Why there are two dead wires

The first plan for this train was a CAN bus. I dropped it to save money and used ESP-NOW instead, and that works well. Today's boards have no CAN transceivers. The wires are there so that I never have to open the connectors again. The plan for the next boards is CAN plus a locomotive board with its own motor driver. Then four wires would do for the whole train: power, ground, CAN H and CAN L. None of that exists yet. See [design notes](../../docs/design-notes.md#next-hardware).
