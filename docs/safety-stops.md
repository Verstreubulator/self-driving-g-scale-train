# Safety stops

The brain decides all of these by itself. "Status" gives the reason in words, `sensor.train25_stop_code` as a number.

| Code | Reason | Limit | Stop | How tested |
|---|---|---|---|---|
| 2 | Stop magnet | input D10 | QUICK | not connected on my train |
| 3 | Home Assistant lost | no heartbeat or no API connection for 5 s, Run on | NORMAL | on the track; once for real, when the Wi-Fi failed |
| 4 | A car is silent | 6 s | NORMAL | on the track and standing |
| 5 | Front reader silent | `front reader timeout` (mine 7 s), longer at low speed: 1.2 × the longest way to the card after the next, and 3 s more until the first card after a start. Optional. In reverse the rear reader is the one that is watched. In the demo and on the way to a stop always: no card for 1.3 laps (5 min without lap times), or the demo's charging card missing for 3 laps | NORMAL | 14 real derailments |
| 6 | Battery low | 19.8 V for 10 s | NORMAL | for real, after 90 laps in a row |
| 7 | Battery hot | 55 °C (131 °F) | NORMAL | **never tried** |
| 8 | Sensor missing | current sensors 10 s, battery temperature 30 s | NORMAL | simulation |
| 9 | Motor jammed | estimated > 2.0 A for 3 s | QUICK | simulation |
| 10 | Firmware update started | | QUICK; if the update blocks the loop, the dead-man timer takes the power off | every update, standing |
| 11 | Over-current alert couldn't be armed | | NORMAL | |
| 12 | Derailed: too slow, or pulls too hard | [details](control.md#derailment-detection-derail_watchh) | QUICK | real derailments (too slow); simulation (pull) |
| 13 | Derailed: cards missing | neither reader has seen a card for about 10 ft | QUICK | one real derailment |
| 20 | Program stuck | 200 ms | HARD | by accident, two false alarms on December 28 |
| 21 | Motor driver fault | FLT pin, interrupt | HARD | **never tried** |
| 22 | Over-current | > 2.0 A supply for 0.3 s, hardware alert of INA260 #2 | HARD | **never tried** |
| 23 | Motor supply sags | > 2 V below the battery for 0.5 s | HARD | **never tried** |
| 24 | Emergency stop | | HARD | on the track, several times |

NORMAL = 20 %/s, QUICK = 100 %/s, HARD = driver asleep at once, **the train coasts**. A quick stop can uncouple or derail cars, so only real problems use it. If only the demo's lap check noticed something, codes 12 and 13 stop with the NORMAL rate.

## Latching

Every stop latches. A stronger stop replaces a weaker one; otherwise the first reason stays. **Resume** unlocks and switches Run off. It never starts the train. Resume is refused while a driver fault or over-current is still present. After a stop, press Resume and wait a few seconds before you switch the train off, or the odometer forgets the miles since then. After you change a setting, leave the train on for a minute.

## Conditions to start

Run is refused (the switch goes back off) while a stop is latched and while the train is on its charger.

**Right after power-up it waits:** until there are 3 fresh readings that say "not on the charger", Run stays on, the motor stays off, and the train then starts by itself.

A silent paired car, a missing sensor, a lost Home Assistant or an alert that can't be armed stop the start as well, but as a latched safety stop: the motor doesn't move, and you have to press Resume. Sensors are only checked from 15 seconds after power-up on.

## Layers

1. **Hardware:** fuse, the pack's protection board, polyfuse for the train line, current limit of the driver, pull-down on PWM (R4): while the ESP32 boots, the driver is awake but gets 0 % and brakes.
2. **Dead-man:** an `esp_timer`, independent of the main loop. If the loop hasn't run for 200 ms, it pulls SLP low by itself.
3. **Interrupts:** driver fault and stop magnet.
4. **The 20 ms loop:** everything else.
5. **Home Assistant:** charging only.

## What is not covered

- **This is a hobby project and not a certified safety system.** Don't let it run where it could hurt someone.
- After a HARD stop the train coasts. On a hill it could roll away. There is no brake.
- **No paired cars means no car stop and no front reader stop.** The train will drive.
- A jam below about 6 V, see [stall detection](control.md#stall-detection).
- Cruise control can't see a motor that is pushed downhill.
- Two lost heartbeats in a row could cause a false "car silent". I haven't seen it, though.
- More in [known issues](design-notes.md#known-issues).
