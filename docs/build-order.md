# Build order

Test every step before you start the next one. If something doesn't work, you know where to look.

1. **Running gear and weights.** Locomotive and cars have to roll well through your tightest curve before you add any electronics.
2. **Order boards and parts:** [ordering](../hardware/README.md#ordering), [parts list](parts-list.md). My boards took one week.
3. **Flash all XIAO modules over USB** while they are loose, and write down their addresses: [installation](installation.md).
4. **Main board** on a bench supply: [bring-up](../hardware/main-board/README.md#bring-up), then Home Assistant with `train_heartbeat.yaml`, `train_controls.yaml` and the dashboard.
5. **Every Car board** on the bench supply: [bring-up](../hardware/car-board/README.md#bring-up). A new car flashes its lamps when it starts and does nothing else until it is paired.
6. **Battery side:** switches, fuse, sensor, and the meter check. Then the Main board runs on the battery: [power](power-and-charging.md#wiring).
7. **First charge.** Set the charger, check the socket with a meter, connect it (red to pin 1). Name the plug and add the other packages. Both switches on, cable in, charger on; Keep Ready then goes on by itself. **Stay next to it from start to finish.** Mine took a little over 2 hours from 22.2 to 24.67 V, and the battery should hardly get warm. If Home Assistant doesn't end the charge, switch the charger off yourself below 0.1 A, and after 4 hours at the latest. From completely empty a healthy charge can take almost that long. If the 4-hour limit ends it, look at the battery and start again.
8. **Battery car:** connect its Car board to the Main board, press "Pair front car", test the lamps, then the reader with a card. Build the second Reader board too.
9. **Locomotive:** [conversion](locomotive.md#conversion). Measure plus and ground before you connect its lamp board.
10. **Cables,** one car at a time: [harness](../hardware/harness/README.md). Then "Forget all cars" and "Pair whole train". Test all lights and the rear reader. Compare the line voltage of the cars: a car that is much lower than the one ahead of it has a bad connector.
11. **For the next two steps only:** switch off "Train Derails" and "Front Reader Silent", because without cards they would stop the train after about 15 seconds. Without them nothing notices a stuck train at low speed, so stay next to it. Cruise control off, Lowest Speed 0.
12. **Wheels in the air.** Charging cable out, Highest Speed 50, speed 40 %, Run. The wheels may start only after 25 seconds, because of the cable check. If nothing turns, try a little more speed before you look for a fault. Try Stop, Emergency stop, Resume.
13. **First laps without cards.** Check every rail joint with your finger. About 50 %, hand near the emergency stop. Slower is not safer: that is where mine came off most often.
14. **Cards:** [map your track](track-and-cards.md#mapping-your-own-track). Highest Speed back to 100, find your `full_speed_v`, and only then measure the lap times. Then set Lowest Speed again and switch both stops on. Leave "Front Reader Silent" off if your cards are far apart.
15. **Stop on a card,** first from a slow speed.
16. **Demo and cruise control,** with your own [motor numbers](control.md#motor-numbers-for-another-locomotive).
17. **Lubricate** after every 24 hours of driving.
