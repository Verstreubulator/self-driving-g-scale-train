# Power and charging

> **Read [safety](safety.md) first. The battery is the dangerous part of this project.** All numbers here fit one battery type and one charger. For any other battery, take the limits from its data sheet.

## Parts

| Part | Mine | Why |
|---|---|---|
| Battery | Tenergy 31942: 6S Li-ion 18650, 22.2 V, 2600 mAh, 5 A continuous, with protection board | Enough voltage for the motor without a boost converter |
| Connector | Amass XT90-S | Anti-spark. So hard to pull apart that I added a battery switch |
| Battery switch, main switch | 2 × Adam Tech SW-T2-4B-A-T1-S-03, 5 A, sealed | See below |
| Fuse | 7.5 A ATC blade fuse, inline holder | Protects the 18 AWG wire against a short. It does not protect the switch or the pack, which are rated 5 A. The train normally takes less than 1.5 A, and the firmware limits the battery to 4.5 A |
| Charging connector | GX12, 2 pins | Screws on |
| Battery temperature | DS18B20, waterproof (Adafruit 381) | Has to touch the battery |
| Charger | Mean Well HLG-40H-24A, set to 24.9 V, 1 A | Constant current, then constant voltage. It starts without sensing a battery |
| Smart plug | Zigbee, Tuya TS011F | The only thing that ends a charge |

## Wiring

![The battery side](images/battery-wiring.png)

1. Battery + → XT90-S → **fuse, as close to the battery as possible** → battery switch → PACK +
2. Battery − → XT90-S → PACK −
3. GX12 pin 1 → CHG +, pin 2 → CHG −
4. Main switch → the two BTN holes. It carries only a small gate current; Q1 on the board switches the power.
5. Power light → J12: cathode to GND, anode through 330 Ω to D0
6. DS18B20 → its header: 3V3, DQ, GND

**PACK is the upper terminal and CHG the lower one, and on both, minus is the upper hole.** If you mix up PACK and CHG, the charging socket carries the battery voltage.

18 AWG silicone wire for 1 to 3. On both switches use the center lug and one outer lug of the same row. One row is enough here. On the battery switch you can use both rows in parallel to share the current.

In my own car the fuse sits after the switch. It works, but before the switch, as drawn here, is better, because then it also protects the wires to the switch. The wires between the battery and the fuse aren't protected by anything, so keep them short and tie them down.

**Check with a meter before the first connection.** Battery switch on, meter on the two loose wires for PACK: +18 to +25 V. A minus sign means they are swapped, and the board has no protection against that. Switch the battery off again before you connect the wires. Do the same with the charging socket before you connect CHG.

A new pack with bare leads is live all the time. The half of the XT90-S with the covered contacts goes on the battery. Cut, strip and solder one wire at a time, and insulate it before you touch the other one.

**Mount the battery** so that it can never slide against the board. Mine sits on self-adhesive velcro in the middle of the car, with a strap. The temperature sensor has to touch it: if it falls off, it measures the air. Take the sensor's wire colors from its own data sheet.

Closing the battery switch can blink the whole train on for a moment, even with the main switch off. Do it with everything plugged in and your hands off the wires.

![The battery car](images/photo-battery-car.jpg)

## The charger

The HLG-40H-24A is an LED driver, a power supply with constant current and constant voltage. **It never ends a charge by itself.** Two screws set it, both with no battery connected:

1. **Vo ADJ** to 24.9 V, with a meter on the output.
2. **Io ADJ** to its minimum, which is 1 A.
3. Unplug it and close the caps.

On the output, red is plus and black is minus.

The mains side: brown = line, blue = neutral, green/yellow = ground. Never leave the ground off. Insulate all joints and add strain relief.

The battery ends up at about 24.6 V, because D1 on the Main board drops a few tenths of a volt. That is 4.1 V per cell, which gives up the last 10 to 15 % of the capacity. [Battery University](https://batteryuniversity.com/article/bu-808-how-to-prolong-lithium-based-batteries) estimates that every 0.1 V less per cell doubles the number of cycles.

**Know what you are copying.** Tenergy says never to use an ordinary power supply for its packs. I do it anyway, and it charges at any time with nobody watching, inside a plastic car. If Home Assistant stops during a charge, the charger holds the pack at about 24.6 V until somebody notices. I accept that in my garage, on bare concrete with nothing flammable around. If you don't, charge only while you are there, or use a real 6S Li-ion charger (25.2 V, 1 A or less) that stops at the end, with the main switch off. Then the brain is off too, and nothing checks the temperature or the time: stay there, and never charge below 41 °F (5 °C). I haven't tried one. It has to start without sensing a battery, because D1 hides the pack, and many chargers don't. Never bypass D1 to make one work.

**Both switches on the train have to be on to charge.** With the battery switch off, nothing charges. With only the main switch off it would charge, but nothing watches it.

## Control loop

```mermaid
flowchart LR
  T["Brain measures V, A, °F"] -->|Wi-Fi| H["Home Assistant<br/>train_charging.yaml"]
  H -->|Zigbee on/off| P["Smart plug"] --> C["Mean Well"] -->|GX12| T
```

The power meter inside the plug isn't used by any rule. The train's own measurements are much better. A plug that only switches would do.

How the brain knows that it is on the charger (`charger_watch.h`): the Main board measures the net battery current. While the motor stands still, the battery always feeds at least the brain itself (0.03 A), so a battery current below 0.015 A means that something else feeds the train. Three readings in a row change the answer. **This only works while the charger is powered.** A cable with a switched-off charger is invisible to the train. That is why there is a cable check. It also can't see the charger while the car lights use more than the charger delivers, so charge with the lights off.

### Rules ("Keep Ready")

| Rule | Value |
|---|---|
| Start | Keep Ready on, Run off, 18.0 to 24.0 V, at or above 43 °F for the last 30 minutes, below 104 °F, no fault latched |
| Full | current below 0.10 A for 3 minutes, not in the first 10 minutes. A battery that is already at 24.2 V or more and takes no current: "battery already full" after 2 minutes, no fault |
| Too cold | below 41 °F, or no temperature reading, for 3 minutes: stop. Starts again after 30 minutes at 43 °F or more |
| Fault, latched, with a notification | no charging current 2 minutes after the plug went on; above 24.75 V for 1 minute; 104 °F; 4 hours |
| Unlock after a fault | Keep Ready off and on, or switch the plug on by hand. After "no charging current", the cable check before Run may still switch the plug on for 25 seconds |
| Brain silent, or no new battery readings | 2 or 3 minutes: plug off. Brain silent for 20 minutes: Keep Ready off |
| Plug still on after a stop | tries again every minute |
| Plug says off but the train still gets current, or doesn't answer for 5 minutes during a charge | one more "off", and a message that asks you to pull the charger out of the wall. **If the plug stops answering, nothing can end the charge** |
| Low battery notification | below 22.0 V for 10 minutes, below 20.5 V for 5 minutes, motor standing, not charging; also right after the train stopped itself because of low voltage |
| Driving | Keep Ready goes off when the train starts |
| Plug switched by a person | On = Keep Ready on, fault cleared. Off = Keep Ready off |
| **Gap** | Below 18 V no rule starts a charge, but a person can still switch the plug on, and no rule stops that. Don't: have such a pack checked first |

Every stop rule is also checked once a minute, so a lost "off" command repeats itself, and a limit that was already passed when Home Assistant started still counts.

Why 41 °F (5 °C): charging a cold lithium-ion cell can plate metallic lithium. That damage is permanent. This charger can't go lower than 1 A, so the train waits.

### Cable check

Before Run, whenever the cable might be in (always on the first start after a drive), Home Assistant:

1. switches the car lights off and the plug on for up to 25 seconds,
2. if "On charger" comes on, refuses Run. The plug goes back to what it was: it stays on if the train was charging,
3. otherwise switches the plug off and starts the train.

If the check isn't possible (battery too cold or hot, fault latched, plug not answering), it asks you to look. The same button within 2 minutes then starts the train. The brain also refuses Run by itself whenever it sees the charger.

After a drive it looks for the cable by itself: one minute after arriving at the charging point, then every 2 minutes for half an hour, otherwise every 15 minutes, for at most 25 seconds, and only at 24.0 V or less and when the battery is warm enough. If the cable is in, Keep Ready goes on again. I added that after the battery had run down to 18.55 V one night.

Two limits: if Run stays on while the train stands (speed 0, or held at a card), a cable you plug in then goes unnoticed until the charger comes on. So press Stop first. And the whole check lives in Home Assistant.

### Plug setup

1. Pair it with Zigbee (mine) and name it `switch.train_charger`. A Wi-Fi plug should work too, but I haven't tried one.
2. Set its "power outage memory" to **off**, so a power failure can't start the charger.
3. Test it with a lamp first. Plug nothing else into it.

## Discharge

| Level | What happens |
|---|---|
| 24.6 V | full |
| 22.0 V, 20.5 V | notifications |
| 19.8 V for 10 s | the brain stops the motor (code 6) |
| about 18.6 V (seen twice; the data sheet says 18.0 V) | the pack's protection board switches everything off |

Below 19.8 V the electronics go on draining the pack. In my test it took only 12 more minutes until the pack cut off. **Switch the battery off when you put the train away.** Recharge an empty pack within a day or two. For long storage, about half full (22 to 23 V), cool and dry.

Never charge a pack that is swollen, dented, wet, hot, leaking or frozen, or that reads below 18 V. Zero volts means that its own board has cut it off. The rules see only voltage and temperature, this charger has no pre-charge stage, and nothing stops you from switching the plug on by hand. Have such a pack checked, or recycle it.

## Measured consumption

Usable capacity from full to 19.8 V: 2.24 Ah of 2.6 Ah.

| Load | Battery current | Time |
|---|---|---|
| Standing, everything on | 0.16 A | 13 h 40 min, measured |
| 1.4 ft/s, 9.5 V at the motor | 0.44 A | about 5 h, calculated |
| 2.3 ft/s, 14.3 V | 0.63 A | about 3½ h, calculated |
| 2.5 ft/s, 15.8 V | 0.65 A | a little under 3½ h, calculated |

The driving rows are averages of 100 laps each (`battery_w` in [the lap data](../data/README.md)) at 23 V, lights off. In a cold garage, with the battery at 51 to 53 °F, I had measured 10 to 15 % more on an earlier day. Hills and lights cost extra too.

`train_battery.yaml` turns the voltage into a percentage: it adds back the voltage drop (0.38 Ω × current) and looks the result up in two measured curves, one for charging and one for discharging. The curves belong to this battery type at 48 to 60 °F.

## Power limit in the firmware

If the battery current is above `pack_max_a` (4.5 A) for 2 seconds, the brain first dims the lights of all cars in steps of 25 %. When they are off, it caps the motor in steps of 5 %. Below 85 % of the limit it gives the motor back first, then the lights.
