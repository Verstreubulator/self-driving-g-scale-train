# Data

From train #25 on its 22.4 ft test oval, December 2026. License: CC BY-SA 4.0.

## `laps-at-fixed-voltage.csv`

Laps without cruise control, averages per setting. 100 % = 15.84 V.

| Column | Meaning |
|---|---|
| `setting_pct`, `motor_v` | Speed setting and volts at the motor |
| `laps` | Laps averaged |
| `lap_s_fastest`, `lap_s_average`, `lap_s_slowest` | Seconds per lap |
| `fps_highest`, `fps_average`, `fps_lowest` | Feet per second |
| `fps_turns`, `fps_straights`, `fps_south_turn`, ... | Feet per second in each part of the oval. The east straight runs downhill, the west one uphill |
| `motor_w`, `motor_w_min`, `motor_w_max` | Motor driver input, watts |
| `motor_a` | Amps at the motor, calculated: (`motor_w` − 0.43 W for the driver itself) ÷ `motor_v` |
| `battery_w`, `battery_mwh_per_lap`, `motor_mwh_per_lap` | Energy |
| `lap_card_missed` | How often the card that times the laps was missed |

## `missed-cards-by-setting.csv`

Passes and misses per speed setting, each reader counted by itself, all laps with the twelve cards. 93,150 passes, 253 misses.

## `missed-cards-by-card-top-speeds.csv`

The same per reader and card, at the two fastest speeds. The rear reader sits higher above the track than the front one.
