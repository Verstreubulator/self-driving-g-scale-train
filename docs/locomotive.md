# Locomotive

Bachmann Big Hauler 4-6-0 on a Bachmann replacement chassis, part 90040, with plastic gears.

| | |
|---|---|
| ![The locomotive](images/photo-loco.jpg) | ![Inside the locomotive](images/photo-inside-25.jpg) |

## Conversion

1. Take the factory circuit board out. Nothing else uses it.
2. **Disconnect the wheels.** On my chassis only the four small front wheels pick up power, through a plug marked TRACK. Leave it unconnected and tape it over.
3. Solder the two motor wires to positions 2 and 5 of the locomotive's cable. Heat-shrink.
4. Measure: no connection between any wheel and either motor wire.
5. Lamps and air sensor: [lamp board or Car board](../hardware/lamp-board/README.md). The old headlight was a small bulb; I drilled out the lamp and put an LED in, which can't be undone.

If the train drives backward later, swap the two motor wires.

## Measured

| What | Value |
|---|---|
| Free running, wheels in the air, new motor, 9 V | 0.26 A |
| Driving the whole train | 0.55 to 0.65 A averaged over a lap at 8 to 16 V, about 1 A with most of the train in a turn, up to 1.9 A for a moment at the start |
| Winding and wire resistance, effective | 3.05 Ω |
| Back-EMF | 5.41 V per ft/s |
| Lowest voltage at which the whole train still creeps | 3.2 V. Below that it got stuck in the turns again and again |
| Drawbar pull, calculated from the current, never measured | about 5 oz on the level, up to about 10 oz uphill in a turn. Most of the motor's work goes into the gears and the locomotive itself: I counted 60 % of the force as reaching the rails, and 70 % of that as pulling the cars |

Bachmann asks for lubrication after every 24 hours of driving. The firmware counts the hours.

## Weight

Traction and staying on the rails both needed weight.

| Vehicle | Total | Added |
|---|---|---|
| Locomotive | 5 lb 5.5 oz | 23 one-ounce wheel weights: 19 in layers on Bachmann's iron weight, 4 at the front |
| Tender, boxcar, tank car, caboose | 2 lb 8 oz each | yes |
| Battery car | 2 lb 10 oz | none, the battery is heavy enough |

Without the weights the cars were too light for my track. Keep the weights away from the gears, the antennas and the card readers (2 inches).

## Speed

#25 came off the track much more often when it went slowly, mostly at the end of a turn. That is why `lowest_speed` is 50 % (7.9 V, 1.1 ft/s). My everyday speeds are 1.5 to 2.5 ft/s. **Reverse is limited to 30 %**, and I use it only when I stand next to the train: one derailment came right after a test in reverse.

## Another locomotive

Measure the motor numbers, the lap times and `full_speed_v` again, and set `motor_stall_a` (well above what it takes on your steepest hill, well below 3.6 A) and `motor_alert_a`. Some of #25's numbers are compiled in:

| Constant | File | Meaning |
|---|---|---|
| `STANDS_PCT` 13.6 | `demo_run.h`, and the same number in `station_stop.h` (`crawl_limit_ms()`), `cruise.h` and `adaptive_cruise.h` | below this setting the motor doesn't turn the wheels |
| `DRAG_A`, `DRAG_ONE_A`, `DRAG_NEW_A` | `speed_hold.h` | "pulls harder than usual", in amps |
| `turn_point_ft` 2.35 | `brain-common.yaml` | nose of the locomotive ahead of the front reader |
| `motor_max_v` 18 | a line in `train25.yaml` (default in `brain-common.yaml`) | the most the motor ever gets |

Two motors on one driver: measure them together. The driver gives about 3.6 A in total; more needs another R5.
