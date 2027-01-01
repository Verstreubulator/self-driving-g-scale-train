# Home Assistant

I use 2026.12; 2026.10 or newer is needed. Files: [`home-assistant/`](../home-assistant/).

![The dashboard on December 27](images/photo-dashboard.jpg)

(Today's version also has Track Speed, the battery in percent and an odometer.)

## Packages

Copy `packages/*.yaml` into a folder `packages` in your configuration, and add to `configuration.yaml`:

```yaml
homeassistant:
  packages: !include_dir_named packages
```

If there is already a line `homeassistant:`, add only the second line under it. Then restart Home Assistant.

| File | What it does | What to change |
|---|---|---|
| `train_heartbeat.yaml` | Calls `esphome.train25_ha_heartbeat` every 2 s. **Without it the train stops after 5 seconds** | Nothing. Keep it out of the recorder; the lines are at the top of the file |
| `train_controls.yaml` | `script.train25_stop`, the Stop button. It also cancels a start that waits for the cable check, which is in `train_charging.yaml` | Nothing |
| `train_charging.yaml` | [Charging rules and cable check](power-and-charging.md#rules-keep-ready) | Battery limits. Your plug must be `switch.train_charger`, its power reading `sensor.train_charger_power` (only for display) |
| `train_battery.yaml` | Battery in percent, time to full | The two curves are for my battery type. Measure yours or leave the file out |
| `train_lights.yaml` | Lights on when the train moves in the dark, off 2 minutes after it stops | `sensor.your_light_sensor` and the two levels. Without a light sensor, leave it out |

> **`train_charging.yaml` works in °F.** If your system uses °C, change 41, 43, 103.9 and 104 to 5, 6, 39.9 and 40 everywhere, also in the messages. Otherwise the limits are wrong: it would not charge below 43 °C, and the limit for a hot battery would never act.

Notifications are persistent notifications inside Home Assistant. Add your phone's notify action to each of them, and test it.

The rules survive a restart: the 4-hour limit keeps counting, a latched fault stays latched. All of it is tested in a real Home Assistant core, see [tests](../tests/README.md).

## Dashboard

1. Install the cards **Mushroom** and **ApexCharts** from the Marketplace (called HACS before Home Assistant 2026.11).
2. Create an empty dashboard with the address `dashboard-trains`, open its raw configuration editor and paste [`trains-dashboard.yaml`](../home-assistant/dashboard/trains-dashboard.yaml).
3. Replace my card numbers and names with yours. They are in nine places, so search the whole file for `5660035`. Search for `15.84`, `15.8 volts` and `°F` as well, if yours are different.
4. Some cards show "unavailable" or "not found" until the charging, battery and lights packages and the plug are there. That is normal.

I left out the parts for my cameras and my lap tests, and the background colors, which need one more add-on.

The dashboard has its own, friendlier names for some settings. [Configuration](configuration.md#on-the-dashboard) lists which entity is behind them.

## Useful entities

"Card" and "tag" mean the same thing: the RFID card under the track.

| Entity | Meaning |
|---|---|
| `switch.train25_run` | Drive. Always off after a restart |
| `number.train25_track_speed` | Target in ft/s for the cruise control. 0 = the speed that the percent setting stands for |
| `number.train25_throttle` | Setting in percent. 0 = stand still, even with a track speed set |
| `button.train25_emergency_stop`, `button.train25_resume` | |
| `switch.train25_stop_at_charging_point`, `..._maintenance_point`, `switch.train25_demo` | |
| `sensor.train25_status`, `sensor.train25_stop_code` | Why it stands |
| `sensor.train25_front_reader_tag`, `..._rear_reader_tag` | Last card, with read time and age |
| `sensor.train25_train_speed`, `..._speed_by_the_motor`, `..._target_speed` | Between the last two cards; from the motor; wanted |
| `sensor.train25_motor_drive_voltage`, `..._motor_power` | For the motor numbers |
| `sensor.train25_lap_time`, `..._odometer`, `..._driving_hours` | |
| `binary_sensor.train25_on_charger`, `..._safety_stop` | |
| `text.train25_stop_at_tag`, `button.train25_release_hold` | One-time hold at any card |

Every card is also sent as the event `esphome.garden_train_tag`, and "Motor log" sends every motor reading as an event, for tests.
