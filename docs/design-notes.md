# Design notes

Why things are the way they are, what went wrong, and what is there but not used.

## Decisions

**Battery instead of track power.** No dirty rails, no reversing loops, no dropouts. The price is weight, charging, and a car given up for the battery. In the garden I have in mind that was an easy choice.

**The brain rides in the battery car.** Short high-current wires, and any locomotive can go in front.

**Radio instead of CAN.** CAN was the first plan. ESP-NOW saved the transceivers and works well, so the two CAN wires are in the harness and do nothing.

**The cars stay off Wi-Fi.** One computer per car times several trains would be dozens of clients on the house network.

**Stops live on the train.** Home Assistant, the Wi-Fi and the PC may all fail.

**A speed setpoint, not a voltage.** At a fixed voltage the speed changes with curves, slope and motor temperature. See [cruise control](control.md#cruise-control-speed_holdh).

**24.9 V at the charger.** About 4.1 V per cell at the battery trades 10 to 15 % capacity for battery life.

## What went wrong

- **Crimping.** Two tools that didn't fit cost me almost half of my terminals and a whole day.
- **Loose cards.** I spent hours measuring the top speed for the readers, and the numbers made no sense. The cards were moving. Fix the simple mechanical thing first, then measure.
- **Going too slowly.** I tried to solve derailments at low speed in software. Driving faster helped more.
- **The track.** My oval is only pushed together. I can't say how much of the improvement after December 28 came from moving it off the crack.
- **Not believing the stop.** When the detector caught its first real derailment, the camera picture looked fine, so Claude, my AI assistant, took it for a false alarm and started the train again. It dragged itself half a lap further and got stuck. Now a person looks at the wheels first.
- **A PC script was in charge of the train.** It quit early, and the train ran about 20 laps unwatched.
- **Cruise control hid derailments** by giving a dragging train more voltage. Now the detector uses the voltage that the motor really gets, and the motor current is watched as well.
- **Timestamps on the wrong side.** I first timed cards by their arrival in Home Assistant. Now every radio message carries the age of the event.
- **The stall limit could never have worked.** I had it at 3.3 A, just below the driver's 3.6 A. But while the driver limits the current, the firmware's estimate reads too low, and a jammed #25 would only have shown about 2.5 A. It is 2.0 A now.
- **Glowing tail lights.** The PCA9685's totem-pole "off" left 1.7 V across red LEDs. Fixed with open drain.
- **Safe mode from short power-ups.** Ten short power cycles in a row put a car into safe mode for 5 minutes, because the boot counter was in flash. It is in RTC memory now.
- **The battery ran down to 18.55 V,** because Home Assistant had switched charging off for a drive and never back on.
- **The forgotten cable.** Until December 31, Run could start the train with a cable that had just been plugged in after a drive. And Run, Emergency stop, Resume within the cable check would have started it by itself. Both turned up in a final review.
- **The charging socket** is only reachable when the train stands in a curve. Think about the plug before you drill the hole.

## Known issues

Found in reviews, not fixed yet. None of them kept the motor running in my setup.

| Issue | Effect |
|---|---|
| With no cars paired, Run is allowed | no car stop, no front reader stop |
| A car left in update mode restarts after 10 minutes, even while driving | the train stops with "car silent" |
| Rolling over the "Stop at tag" card during a safety stop | Status shows "held at tag" instead of the reason. The stop itself stays |
| Power-off after a stop without Resume | odometer and changed settings since the stop are lost |
| Broken air sensor in the locomotive | its last reading stays on the display |
| A plug integration that raises an error on "off" | the fault isn't latched and no message appears. Zigbee2MQTT isn't affected |
| No brake on HARD stops | the train coasts, possibly downhill |
| Cruise control can't see a motor pushed downhill | untested on hills |
| Possible false "derailed" uphill below 40 %, false "reader silent" with 1 to 2 %/s acceleration | not seen on my oval |
| Current budget counts 10 mA per lamp, red ones take up to 14 mA | matters only with many red lamps |
| Motor heat isn't updated on the display while parked, "Turn boost" does nothing with the motor numbers set | display only |
| Main board without reverse polarity protection, J1 of the Car board without a key | see the [board](../hardware/main-board/README.md) [pages](../hardware/car-board/README.md) |

## There but not used

| What | Today | Why it is there |
|---|---|---|
| LED1 on the Main board | empty, my power light is on J12 | Meant for the power light, but the firmware can't switch it |
| Positions 3 and 6 in every connector | wires in place, connected to nothing | CAN bus on the next boards |
| STOP header, D10 on the Main board | empty | A magnet sensor as an extra stop point |
| I2C headers | empty | Sensors, for example temperature and humidity |
| D6 on the Main board, TX on J1 pin 12 of the Car board | empty, cap on J1 | Spare pins |
| Output for addressable LEDs | empty | Colored strips |

## Next hardware

What I plan. **None of it exists yet.**

- LED1 switched by the firmware
- A temperature and humidity sensor on the Main board
- CAN instead of ESP-NOW
- A full locomotive board with its own motor driver, fed from the same two power wires as everything else. The motor wires through the train would be gone, and four wires would do: power, ground, CAN H, CAN L.

That locomotive board is a different thing from the small [lamp board](../hardware/lamp-board/README.md) in #25 today.
