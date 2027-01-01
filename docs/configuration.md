# Configuration

Almost everything is in [`firmware/train25.yaml`](../firmware/train25.yaml). Values in my files are for #25 on my oval. MAC addresses in this repository are made up.

## `train25.yaml`

| Setting | Meaning | Mine |
|---|---|---|
| `known_cars` | MAC addresses, **front reader car first, rear reader car last**, all others in between (also the tender). Up to 8 | |
| `car_names` | Names in the same order. The names in the `car1:` to `car4:` lines must match | battery car, tender, box car, caboose |
| `loco_mac` | MAC address of the locomotive's board. Empty = none | |
| `charging_card`, `slow_card`, `early_card` | Stop, slow-down and early card for the charging point | 5586368, 5586373, 5610773 |
| `maintenance_card`, `maintenance_slow_card`, `maintenance_early_card` | The same for the second place | 5660035, 6743324, 5610738 |
| `track_cards`, `track_lap_ft`, `track_turns` | [Track map](track-and-cards.md#mapping-your-own-track) | 12 cards, 22.4 ft |
| `lap_times`, `lap_times_ft` | Lap times at fixed voltage, and the lap they belong to | 8 entries, 22.4 ft |
| `full_speed_v` | Motor voltage at 100 % | 15.84 |
| `lowest_speed` | Lower limit for normal running, % | 50 |
| `motor_ohm`, `motor_v_per_fps` | [Motor model](control.md#motor-numbers-for-another-locomotive) | 3.05, 5.41 |
| `slower_in_turns`, `slower_when_cold`, `motor_usual_w` | Feed-forward of the cruise control | 1.9, 3.3, 0.67 |
| `motor_stall_a`, `motor_alert_a` | Jam and over-current limits | 2.0, 2.0 |
| `pack_low_v`, `pack_hot_c` | Battery limits | 19.8, 55 |
| `odometer_start_ft`, `odometer_start_h` | For a train that has driven before | 0, 0 |

Once you have changed one of the six card numbers, Lowest Speed, Slower in Turns or Slower When Cold on the settings page, the page counts and not the file.

More substitutions with their defaults are at the top of [`brain-common.yaml`](../firmware/garden-train/brain-common.yaml).

## In each car's file

| Setting | Meaning |
|---|---|
| `chip:` line | `car-chip-c6.yaml` or `car-chip-s3.yaml` |
| `lamps_fitted` | Bit mask of the used lamp outputs, for the current budget |
| `strip_full_ma`, `lights_budget_ma` | In `garden-train-car-wifi.yaml`: what your strip draws at 100 %, and the limit per car. The tender has its own values in its file |
| `strip_max_duty` | In `car-common.yaml`: plain strips never get more than 70 %. Exception: with "Dim reader cars" off, the strips of the first and the last car run at 100 % |
| `brain_mac` | Only in the locomotive's file |

## On the dashboard

Stored in the brain's flash. **\*** = the firmware starts with another value, so set it once.

| On the dashboard | Entity | Mine | Starts with |
|---|---|---|---|
| Highest Speed | `number.train25_max_throttle` | 100 % | same |
| Lowest Speed | `number.train25_lowest_speed` | 50 % | same |
| Starting Rate | `number.train25_acceleration` | 10 %/s | same |
| Stopping Rate | `number.train25_deceleration` | 10 %/s | same |
| Crawl Speed * | `number.train25_crawl_speed` | 30 % | 36 % |
| Front Reader Timeout * | `number.train25_front_reader_timeout` | 7 s | 10 s |
| Slower in Turns | `number.train25_slower_in_turns` | 1.9 % | same |
| Slower When Cold | `number.train25_slower_when_cold` | 3.3 % | same |
| Demo * | `number.train25_demo_first_laps`, `..._first_speed`, `..._second_laps`, `..._second_speed` | 5 laps at 74 %, 5 at 85 % | 5 at 65 %, 5 at 75 % |
| Headlight and tail lights | `number.train25_headlight_and_tail_lights_level` | 80 % | same |
| Outside lamps | `number.train25_outside_lamps_level` | 60 % | same |
| Inside lights | `number.train25_inside_lights_level` | 40 % | same |
| Lights: Auto, On, Off | `input_select.train25_lights` | Auto | Auto |
| Cruise Control * | `switch.train25_cruise_control` | on | off |
| Automatic stop: car silent | `switch.train25_stop_if_a_car_goes_silent` | on | on |
| Automatic stop: Home Assistant lost | `switch.train25_stop_if_home_assistant_is_lost` | on | on, also after every restart |
| Automatic stop: Train Derails | `switch.train25_stop_if_the_train_derails` | on | on |
| Automatic stop: Front Reader Silent * | `switch.train25_stop_if_the_front_reader_is_silent` | on | off, until you have cards all around the track |
| Auto On Below, Auto Off Above * | `input_number.train25_lights_on_below`, `input_number.train25_lights_off_above` | 12 lx, 18 lx | 1 lx |

## If your train is different

- **More or fewer cars:** `known_cars`, `car_names`, the `carN:` lines in `train25.yaml`, `lamps_fitted` per car, and the cars' cards on the dashboard.
- **Another locomotive:** see [locomotive](locomotive.md#another-locomotive).
- **No board in the locomotive:** empty `loco_mac`, remove the `loco:` line, and take the locomotive out of the "Not connected" message on the dashboard.
- **Another battery:** the firmware is made for 6S Li-ion (18 to 25.2 V). It doesn't work correctly below 15 V or above 27 V.
- **No derailment detection:** leave `track_cards` and `lap_times` empty. Cruise control is then off too.
- **More trains:** every train needs its own name, number, keys and addresses. I have only run one.
