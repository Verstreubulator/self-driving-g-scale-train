# Motion control

Everything here runs on the brain, in a 20 ms loop.

## Units

Most settings are in percent, and 100 % is **not** the battery voltage. It is a fixed `full_speed_v` = 15.84 V at the motor. The brain measures the battery and scales the PWM duty cycle (2 s filter), so 50 % is 7.9 V with a full and with an almost empty battery. Without a fresh battery reading it assumes 25.2 V, so the error is always on the slow side.

| Setting | Volts at the motor | Speed with cruise control | One 22.4 ft lap |
|---|---|---|---|
| 30 % | 4.8 | 0.55 ft/s | 41 s |
| 50 % | 7.9 | 1.1 | 20 s |
| 60 % | 9.5 | 1.4 | 16 s |
| 70 % | 11.1 | 1.7 | 13 s |
| 80 % | 12.7 | 2.0 | 11 s |
| 100 % | 15.8 | 2.5 | 9 s |

Speeds are real feet per second, not scale speeds.

### Why 15.84 V

The motor and the battery could do more. The card readers can't. The faster the train, the shorter a card is in range. Fixed voltage, cards glued down, December 26, both readers counted together:

| Volts | ft/s | Missed cards |
|---|---|---|
| 10.8 | 1.5 | 0 of 261 |
| 15.1 | 2.3 | 0 of 115 |
| 15.8, motor cool | 2.4 | 0 of 181 |
| 15.8, motor warm | 2.45 | 7 of 209 (3 %) |
| 16.2 | 2.5 | 14 of 227 (6 %) |
| 17.3 | 2.7 | 12 of 112 (11 %) |

The limit is the speed, not the voltage. With cruise control, the voltage may go above 15.84 V to hold a speed uphill, up to `motor_max_v` = 18 V. Bachmann doesn't publish a motor limit that I could find, apart from 16 V for running with the smoke unit on. 18 V is my own choice.

To find yours: drive laps at rising speeds, count the misses, then set `full_speed_v`.

## Ramps

| | Rate | Used for |
|---|---|---|
| Normal speed changes | 10 %/s, adjustable | Run, Stop, new speed |
| Stop on a card, final | 74 %/s | from the crawl only |
| NORMAL safety stop | 20 %/s | see [safety stops](safety-stops.md) |
| QUICK safety stop | 100 %/s | |
| HARD safety stop | immediately off, driver asleep, train coasts | |

Normal running is never slower than `lowest_speed` (50 %), because my locomotive derailed much more often below that. Ramps, the crawl to a card and reverse may be slower. Reverse is limited to 30 %, and the direction changes only at standstill and switches Run off.

With Run on and the motor at 0 %, the driver stays awake and brakes. Two seconds after standing still with Run off, it sleeps.

**Regeneration:** a slowing motor is a generator. If the motor supply goes above 27 V, the brain holds the duty cycle for up to 3 seconds before it goes on braking.

## Cruise control (`speed_hold.h`)

Same voltage, different speed: curves, slopes and a cold motor all matter. So the setpoint is a speed, and the voltage floats.

The motor is its own tachometer. Its back-EMF is proportional to its speed:

```
V_motor = R · I_motor + k · v        R = 3.05 Ω    k = 5.41 V per ft/s
v       = (V_motor − 3.05 · I_motor) / 5.41
```

Current is measured on the supply side of the driver, so `I_motor = (V_supply · I_supply − 0.43 W) / V_motor`. The 0.43 W is what the driver uses itself.

| Parameter | Value |
|---|---|
| Update rate | 8 per second (INA260 average over 64 samples) |
| Gain per update, of the missing voltage | 0.4 + 0.3 × ft/s, at most 0.9 |
| Authority | +2 V, −4 V around the nominal voltage |
| Slew rate | 4 V/s |
| Fades in | between settings of 12 and 18 % |

**The cards are the reference.** Every 6 to 20 ft (about 10 s of driving) the brain compares the distance from the motor model with the real distance between cards. It corrects half of the difference, split between `k` and `R` by how wrong each is likely to be (3 % and 12 %). Limits: `k` ±12 %, `R` 0.6 to 1.5 times. A difference above 25 % is ignored, because that is a missed card, wheel slip or a derailment. The corrections are forgotten at power-off.

Two effects that the motor can't see are fed forward:

- `slower_in_turns`: in my R1 curves the train is 1.9 % slower than its wheels say, per ft/s, blended over half a foot at both ends of a turn. `track_turns` says where the turns are and `turn_point_ft` how far the nose of the locomotive is ahead of the front reader (2.35 ft).
- `slower_when_cold`: 3.3 % slower with a cold motor. The brain counts heat from the current with a time constant of 850 s. At start-up it assumes a warm motor.

It works only forward, and it needs `track_cards`, `track_lap_ft` and `lap_times`. With `motor_ohm` and `motor_v_per_fps` at 0, an older cruise control is used that only learns from the cards.

Result on my oval: 19 of 20 readings within 2 % from 0.7 to 2 ft/s, 4 % at the slowest speed and 2.5 % at the fastest ([table](test-results.md#speeds)).

![Speed variation, fixed voltage against cruise control](images/chart-cruise-control.png)

### Motor numbers for another locomotive

I did this once, so take it as a suggestion.

1. Cruise control off. Warm up for half an hour.
2. Ten laps at each of five or more speeds, as far apart as runs safely. `lowest_speed` raises anything below it, so set it to 0 for this. Write down "Motor drive voltage", the lap time, and the average of "Motor power" over the ten laps, from the history. Single readings are useless, because turns need much more power than straights.
3. `I = (P − 0.43) / V`, `v = lap length / lap time`.
4. Least squares fit of `V = R·I + k·v` **without a constant** (spreadsheet: `LINEST(..., FALSE)`).
5. Start with `slower_in_turns`, `slower_when_cold` and `motor_usual_w` at 0.

For the same chassis, my numbers are a good start: the cards can correct them within the limits above.

## Stopping on a card (`station_stop.h`)

```mermaid
flowchart TD
  A["ARMED<br/>button pressed, train keeps its speed"] -->|"early card, above 70 %"| E["ease down to 70 %"]
  E -->|slow-down card| S
  A -->|"slow-down card"| S["SLOWING<br/>10 %/s down to the crawl, 4.5 s at most"]
  A -->|"slow-down card missed, or early card<br/>missed and still above 72 %"| L["one more lap, once"]
  L --> A
  S -->|target card| B["BRAKING<br/>74 %/s to zero"]
  S -->|"target card missed"| T["stops 22 s after the slow-down card<br/>(30 % crawl; 16 s at 36 %)"]
  B --> D["AT_POINT"]
```

- Slow-down card about 5 ft before the target. Put it where the locomotive has left the curve: mine derailed again and again when it went slowly at the end of one.
- Early card another 9 ft before that, only needed above 70 %.
- The stop always starts from the same crawl (30 %, 4.8 V), so the distance hardly depends on the speed before it. Nine test stops with glued cards: all within about a quarter of an inch.
- One more lap, once: if it missed the early card and is above 72 % at the slow-down card, or if it missed the slow-down card. The second time it stops anyway, with a longer way.
- Without an early card in the settings it slows down at once from any speed, faster than 10 %/s above 75 %, so that it reaches the crawl within 4.5 s.

"Stop at tag" is simpler: a one-time hold at any card with the normal ramp, released by "Release hold". It is meant for a dispatcher later on.

## Derailment detection (`derail_watch.h`)

I expected a derailed train to stop reading cards. It doesn't. #25 dragged itself along for most of a lap and read its cards, only slowly. Cruise control makes that worse: it gives a dragging train more voltage.

So the brain integrates how far the train should have come since the last card, from the voltage the motor really gets and the table of lap times. It divides that by the known distance between the cards. Every stretch between two cards learns its own normal ratio (3 passes, then a moving average with weight 0.25), so curves, slopes and misplaced cards cancel out. Both readers are watched separately. QUICK stop when:

| Condition | Code |
|---|---|
| both readers > 10 % and half a foot behind normal | 12 |
| one reader > 45 % and half a foot behind | 12 |
| **both** readers without a card for longer than the way to the card after the next one (at least 7.5 ft) × 1.25 + 1 ft | 13 |
| cruise control: motor current above the learned normal by 0.28 A on two stretches in a row, or 0.5 A on one | 12 |

Half a foot, because cards get moved and never lie exactly where they were. One missed card is fine. One dead reader alone never triggers code 13; for the front reader that is the job of the front reader timeout (code 5). Every stretch learns its normal motor current in two laps; until then, 0.7 A above the average counts as too much. A stretch learned at a speed more than 1.5 times different counts as unknown.

**Requirements, or it is silently off:** `track_cards`, `track_lap_ft`, `lap_times`. A typing error shows up in "Status". Empty lists don't. Only forward.

Separate from this: **the front reader timeout** (code 5) caught 14 of 18 real derailments. Use both.

### Stall detection

Above 20 % duty, supply current divided by duty is an estimate of the motor current. More than `motor_stall_a` (2.0 A) for 3 seconds is a jam, code 9.

The limit has to be well below the driver's own current limit (about 3.6 A). While the driver chops, the real duty is lower than the commanded one, so the estimate reads too low. I first had 3.3 A, and that would never have worked: a jammed #25 should only reach about 2.5 A. This is calculated and simulated. I didn't jam the real locomotive. Below about 6 V a jammed #25 doesn't even draw 2 A. There, only the front reader timeout and the derailment detection help.

## Demo (`demo_run.h`)

A laps at one speed, B laps at another, then a stop at the charging point. It stops when the charging card wasn't read for 3 laps. If the derailment detection isn't active, the demo has two simple checks of its own: a lap that takes 17 % longer than expected, and no card in time.
