# Radio protocol

The boards in the train talk with [ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/network/esp_now.html), without a router. Definition: [`train_proto.h`](../firmware/garden-train/train_proto.h). The brain is on the house Wi-Fi at the same time, so both have to use the **same channel**.

## Channel

The firmware expects channel **11**. Fix your router's 2.4 GHz channel; on "Auto" it can move and take the train with it.

For another channel, change `HOME_CHANNEL` in `car_logic.h` and `loco_logic.h`. If it is not 1, 6 or 11, also put it first in the `HUNT` list in both files. That is where a board looks after it has lost the brain.

How I picked mine: with a phone and [WiFiAnalyzer](https://github.com/VREMSoftwareDevelopment/WiFiAnalyzer) (turn off "Wi-Fi scan throttling" in Android's developer options), I walked along the track and looked at channels 1, 6 and 11, the three that don't overlap in the US. I chose the one with the fewest strong neighbors and set the channel width to 20 MHz. If you use Zigbee, for example for the charger's plug, check that too: Wi-Fi channel 1 covers Zigbee channel 11, which is mine. The app shows which networks exist and not how busy they are. My channel is busy about half of the time, and the train copes.

## Frames

Packed structs, little-endian. Every frame starts with `'G' 'T' version type`. Version is 1.

| Type | Name | Direction | When |
|---|---|---|---|
| 1 | HELLO | car → broadcast | unpaired, or the brain silent for 60 s |
| 2 | WELCOME | brain → car | pairing: train number, index, count |
| 3 | HEARTBEAT | car → brain | every 2 s ± 0.3 s, and only every 10 s after 10 s without the brain. The locomotive's has three extra fields: air temperature, humidity, chip temperature |
| 4 | TAG | car → brain | a card was read; repeated every 150 ms until acknowledged, for 10 s |
| 5 | TAG_ACK | brain → car | answers a TAG |
| 6 | LIGHTS | brain → car | 16 lamp levels, strip level, RGB, flags, and "the train is running" (the boards' small LEDs stay dark then) |
| 7 | RELEASE | brain → car | "forget me" |
| 8 | UPDATE | brain → car | turn Wi-Fi on for 10 minutes |

**Version rule: never raise `PROTO_VERSION`.** Boards only accept an exact match, and during an update some cars are always older than others. New fields go at the end of a struct. `check_frame()` accepts frames that are longer than needed, so older boards ignore them.

## What makes it reliable

- **Idempotent lights.** The brain keeps a version number. Every heartbeat carries the version that the car has applied. If it differs, the brain sends LIGHTS again. A lost message repairs itself within about 2 seconds.
- **Tags: at least once, filtered to exactly once.** Sequence number plus a random boot ID per car; the brain remembers the last 8 numbers. A car can hold 8 unacknowledged reports.
- **Tags carry their age, not a time.** `age_us` is the time since the card came into range, measured right before each send. A report that arrives 3 seconds late still has the right moment. Before I did that, I timed the cards by when the messages reached Home Assistant, and my speed measurements were wrong.
- **Rate limits.** A token bucket of 20 frames per second per board (5 in the locomotive), plus 40 urgent frames (acknowledge, welcome, release) on the brain.
- **Quiet while reading.** The reader listens for a weak 125 kHz signal. From the moment its TIR pin rises until 50 ms after the number has arrived, that car doesn't transmit (at most 100 ms, or 1 s in a row). While moving, a reader car sends its heartbeat right after a card (within 400 ms), and after 3 s at the latest.

Lights of the two reader cars can also be kept fully on or off instead of dimmed ("Dim reader cars"), in case the 1 kHz dimming disturbs a reader. On my train dimming is fine.

## Losing each other

- **Brain hears nothing from a car for 6 s:** the train stops (code 4).
- **Car hears nothing from the brain for 30 s:** it looks on channels 11, 1 and 6. After 60 s it also broadcasts HELLO.
- **The locomotive hears nothing for 60 s:** the headlight comes on by itself. The train keeps going.

## Pairing

The roster is stored in the brain's flash, in train order. `known_cars` in `train25.yaml` lists the MAC addresses front to rear. **Pair whole train** then takes them in that order, one after the other, with a 60 s window for each. A car joins the roster only after its first heartbeat (within 15 s), so a half-finished pairing never leaves a dead entry.

The first car must be the one with the front reader, the last one the one with the rear reader. A car that belongs to another brain is never taken. Holding the BOOT button of a XIAO for 5 seconds unpairs that car.

The locomotive's board isn't paired. The two boards know each other by address: `loco_mac` in the brain, `brain_mac` in the locomotive.

## Security

**ESP-NOW is not encrypted or authenticated here.** Somebody nearby with an ESP32 could send false frames. For a toy train in my garage I accept that. The Wi-Fi side uses ESPHome's encrypted API. The Wi-Fi updates of the cars have no password of their own; they are only possible during the 10 minutes after you ask for them.
