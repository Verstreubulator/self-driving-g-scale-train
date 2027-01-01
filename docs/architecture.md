# Architecture

![What rides where](images/train-overview.png)

## Who does what

```mermaid
flowchart TB
  HA["Home Assistant<br/>dashboard, charging rules,<br/>lights by room light"]
  PLUG["Smart plug + charger"]
  subgraph Train
    BRAIN["Main board, the 'brain'<br/>XIAO ESP32-S3<br/>motor, all safety stops, speed, position"]
    C1["Car board: battery car<br/>front card reader"]
    C2["Car board: tender"]
    C3["Car board: boxcar"]
    C4["Car board: caboose<br/>rear card reader"]
    L["Lamp board: locomotive<br/>two lamps, air sensor"]
  end
  HA <-->|"Wi-Fi, ESPHome API (encrypted)"| BRAIN
  HA -->|Zigbee| PLUG
  BRAIN <-->|ESP-NOW| C1
  BRAIN <-->|ESP-NOW| C2
  BRAIN <-->|ESP-NOW| C3
  BRAIN <-->|ESP-NOW| C4
  BRAIN <-->|ESP-NOW| L
```

**The one rule behind everything: whatever has to stop the train runs on the train.** Home Assistant gives orders and looks after the charger. It is never needed to stop. If it disappears, the brain notices within 5 seconds and stops by itself. I learned that the hard way, when a test script on my PC quit early and the train drove about 20 laps with nobody watching.

- **Brain.** The only board that controls the motor and the only one on the house Wi-Fi. It owns the state machine, the safety stops, the speed control and the roster of cars.
- **Car boards.** Lamps, strips and, in two cars, a card reader. They never decide anything about movement.
- **Locomotive board.** Two lamps and a sensor. It is not a car: its silence never stops the train.
- **Home Assistant.** User interface, heartbeat, charging rules, cable check, automatic lights.

## Vehicles, front to rear

| Vehicle | Board | Firmware |
|---|---|---|
| Locomotive, Bachmann Big Hauler 4-6-0 on chassis 90040 | [lamp board](../hardware/lamp-board/README.md) or a Car board | `train25-brgs25-loco*.yaml` |
| Tender | Car board (XIAO ESP32-S3) | `train25-brgs25-tender.yaml` |
| Battery car | Main board, Car board, front Reader board, battery, switches, fuse, charging socket | `train25.yaml`, `train25-bfcc588-boxcar-rfid.yaml` |
| Boxcar | Car board | `train25-bfcc588-boxcar.yaml` |
| Tank car | none, cables pass through | |
| Caboose | Car board, rear Reader board | `train25-brgs401-caboose-rfid.yaml` |

About 7.5 ft (2.3 m) and 18 lb (8 kg) together. The brain rides next to the battery, so the wires with the highest current stay short and the locomotive can be swapped. The firmware allows up to 8 cars per brain.

## Firmware structure

Everything is [ESPHome](https://esphome.io/): YAML for hardware and entities, C++ headers for logic. Each board has one singleton (`train::Brain`, `train::Car`, `train::Loco`) that the YAML feeds and calls.

| File | Role |
|---|---|
| [`train25.yaml`](../firmware/train25.yaml) | The train's own file: cars, cards, speeds, limits, motor numbers |
| [`brain-common.yaml`](../firmware/garden-train/brain-common.yaml) | Every brain entity, sensor setup, intervals |
| [`brain-chip-s3.yaml`](../firmware/garden-train/brain-chip-s3.yaml) | Pin map |
| [`brain_logic.h`](../firmware/garden-train/brain_logic.h) | Main loop, ramps, safety stops, pairing, lights, power limit |
| [`speed_hold.h`](../firmware/garden-train/speed_hold.h) | Cruise control: the motor as speedometer |
| [`derail_watch.h`](../firmware/garden-train/derail_watch.h) | Derailment detection from card timing |
| [`station_stop.h`](../firmware/garden-train/station_stop.h) | Stopping on a card |
| [`demo_run.h`](../firmware/garden-train/demo_run.h) | N laps, then a stop; also holds the table of lap times |
| [`charger_watch.h`](../firmware/garden-train/charger_watch.h) | "Am I on the charger?" from the battery current |
| [`cruise.h`](../firmware/garden-train/cruise.h), [`adaptive_cruise.h`](../firmware/garden-train/adaptive_cruise.h) | Two older cruise controls, used only if the motor numbers are 0 |
| [`train_proto.h`](../firmware/garden-train/train_proto.h) | Radio messages, shared by all boards |
| [`car_logic.h`](../firmware/garden-train/car_logic.h) | Car board: lamps, strip, reader, radio |
| [`loco_logic.h`](../firmware/garden-train/loco_logic.h) | Locomotive board |
| [`garden-train-car-wifi.yaml`](../firmware/garden-train-car-wifi.yaml), `car-common.yaml`, `car-wifi-monitor.yaml`, `car-chip-*.yaml` | What the cars share. Never installed by themselves |

The logic headers that matter most (`speed_hold.h`, `derail_watch.h`, `station_stop.h`, `demo_run.h`, `charger_watch.h`, `cruise.h`) don't depend on ESPHome, so they compile and run on a PC. `brain_logic.h` does too with a set of stubs. See [tests](../tests/README.md).

## Timing

| What | Interval |
|---|---|
| Control loop of the brain | 20 ms |
| Dead-man timer (separate `esp_timer`) | checks every 50 ms, trips at 200 ms |
| Motor voltage and current (INA260 #2, average of 64 samples) | 125 ms |
| Battery voltage and current (INA260 #1) | 1 s |
| Motor driver fault, stop magnet | interrupt |
| Heartbeat of every car and of the locomotive | 2 s ± 0.3 s; a moving car with a reader: right after a card, 3 s at the latest |
| Heartbeat from Home Assistant | 2 s, lost after 5 s |

Flash writes (odometer, settings, roster) happen only while the motor driver sleeps, because a flash write blocks the loop.
