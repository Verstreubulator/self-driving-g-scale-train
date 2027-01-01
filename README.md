# Self-driving G scale train

Firmware, circuit boards and Home Assistant files for a battery-powered garden railway train that drives by itself: an ESP32 board in almost every car, RFID cards under the track, closed-loop speed control from the motor's back-EMF, derailment detection, and charging under the control of Home Assistant.

![Train #25 on its test track](docs/images/photo-train.jpg)

I am a hobbyist. This project is **built and tested together with Claude**, an AI, see [below](#built-with-claude). We do this for fun, and there are surely better ways to do many of these things. If you come from the train side, [the same train on my blog](https://6677line.blogspot.com/2027/01/build-self-driving-g-scale-train-plans.html) is probably the nicer read.

> **Read [safety](docs/safety.md) before you build.** There is a lithium-ion battery and a mains-powered charger in this project, and it is not a certified safety system.

## What it does

- Drives on a 6S Li-ion battery. The rails carry no power.
- Knows where it is from 125 kHz RFID cards under the track, with two readers.
- Holds a speed in feet per second. The motor is the tachometer, and the cards correct it.
- Stops on a chosen card, within about a quarter of an inch in nine test stops.
- Notices derailments, jams, silent cars, a lost Home Assistant, and sensor failures, and stops **by itself**. Nothing outside the train is needed to stop it.
- Charges when the cable is in, within temperature, voltage and time limits, and refuses to drive off with the cable in.
- Lamps in most cars and light strips in three, controlled over ESP-NOW. Only one board per train is on Wi-Fi.

## Status, December 31, 2026

**One train, one indoor oval, one week.** Please take it as that.

| | |
|---|---|
| Driven | about 5,780 laps, 24.5 miles, 35 hours |
| Speed | 0.23 to 2.5 ft/s. From 0.7 to 2 ft/s it stays within 2 % of the set speed in 19 of 20 readings |
| Derailments | 23. Since the train watches for them, it noticed 18 of 18 |
| Never tried on hardware | stops for over-current, driver fault, supply sag, overheated battery |
| Only simulated | jammed motor, missing sensors, derailments above 1.1 ft/s with cruise control |
| Not tried at all | hills, rain, real cold, a second train, this public copy of the firmware on a second train |
| Not built | contact charging, wired data bus, sound, smoke |

Details: [test results](docs/test-results.md), [known issues](docs/design-notes.md#known-issues).

## How it fits together

```mermaid
flowchart LR
  HA["Home Assistant"] <-->|Wi-Fi| B["Main board: brain<br/>ESP32-S3, motor driver,<br/>2 × INA260"]
  B <-->|ESP-NOW| C["Car boards<br/>ESP32-C6, lamps, strip"]
  B <-->|ESP-NOW| L["Locomotive board<br/>lamps, air sensor"]
  C --- R["Reader boards<br/>ID-12LA"]
  B --> M["Motor"]
  HA -->|Zigbee| P["Smart plug, charger"]
```

![What rides where](docs/images/train-overview.png)

| Board | Size | Per train |
|---|---|---|
| [Main board](hardware/main-board/README.md) | 92 × 60 mm | 1 |
| [Car board](hardware/car-board/README.md) | 72 × 32 mm | 1 per lit car |
| [Reader board](hardware/reader-board/README.md) | 24.4 × 35.3 mm | 2 |
| [Lamp board](hardware/lamp-board/README.md), hand-wired | | 1, or use a Car board |

## Where to start

| I want to | Go to |
|---|---|
| understand it | [Architecture](docs/architecture.md), [motion control](docs/control.md), [radio protocol](docs/radio-protocol.md), [safety stops](docs/safety-stops.md) |
| build it | [Build order](docs/build-order.md), [parts list](docs/parts-list.md), [hardware](hardware/README.md), [harness](hardware/harness/README.md), [power and charging](docs/power-and-charging.md), [locomotive](docs/locomotive.md), [cards and track](docs/track-and-cards.md) |
| install it | [Installation](docs/installation.md), [configuration](docs/configuration.md), [Home Assistant](docs/home-assistant.md) |
| try the logic without a train | [Tests](tests/README.md): the whole brain runs on a PC |
| see measurements | [Test results](docs/test-results.md), [data](data/README.md) |
| know what went wrong | [Design notes](docs/design-notes.md) |
| read the stories behind it | [The posts on my blog](docs/references.md#the-same-train-on-my-blog) |

To look at the logic in two minutes, without any hardware:

```
cd tests/host
make -j
```

## Repository

```
firmware/         ESPHome configurations and C++ logic, one file per board
home-assistant/   packages (heartbeat, controls, charging, battery, lights) and the dashboard
hardware/         KiCad projects, fabrication files, readable schematics, harness
docs/             everything in words
tests/            simulated train on a PC, charging rules in a Home Assistant core
data/             laps and missed cards as CSV
```

The name `train25` comes from the number on the locomotive, a Bachmann Big Hauler 4-6-0 lettered for the Rio Grande Southern. The car names in the file names are mine too: `brgs` = Bachmann Rio Grande Southern, `bfcc` = Bachmann Florence & Cripple Creek.

## Built with Claude

Claude, Anthropic's AI, was used extensively throughout this project.

No engineer has reviewed any of this. What speaks for it is what we measured, on one train. What speaks against it is in the [known issues](docs/design-notes.md#known-issues) and in [what went wrong](docs/design-notes.md#what-went-wrong), including one mistake Claude made while it was watching the train. Please check things yourself before you trust them.

## Questions, mistakes, your own train

Please open an issue. If you find something wrong, I would really like to know, and if you build one, I would love to see it. I do this in my spare time, so an answer may take a while.

## License

Code GPL-3.0-or-later, hardware CERN-OHL-S-2.0, text, pictures and data CC BY-SA 4.0. Details in [LICENSE.md](LICENSE.md).
