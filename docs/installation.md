# Installing the firmware

Needs [ESPHome](https://esphome.io/) **2026.12.1** or newer. On December 31, 2026, and January 1, 2027, all seven configurations compiled from an empty folder with 2026.12.1. That only proves that the files are complete. I have not installed this public copy on a second train.

## First time

1. Get the `firmware/` folder. Copy `secrets.example.yaml` to `secrets.yaml` and fill it in. Generate your own API keys (32 random bytes, base64). `secrets.yaml` is in `.gitignore`. Never publish it.
2. Set your [radio channel](radio-protocol.md#channel).
3. Flash every XIAO over USB **before** you solder it to its board. If it is already on a board, switch the train off first: never USB and train power at the same time.

   ```
   esphome run train25.yaml
   ```

   Write down its MAC address and label the module. It has six pairs of characters. The ESP32-C6 shows a longer one too; take the one called BASE MAC.

   | Board | File |
   |---|---|
   | Main board | `train25.yaml` |
   | Locomotive, lamp board | `train25-brgs25-loco.yaml` |
   | Locomotive, Car board | `train25-brgs25-loco-car-board.yaml` |
   | Tender | `train25-brgs25-tender.yaml` (ESP32-S3; for a C6 change the `chip:` line) |
   | Battery car | `train25-bfcc588-boxcar-rfid.yaml` |
   | Boxcar | `train25-bfcc588-boxcar.yaml` |
   | Caboose | `train25-brgs401-caboose-rfid.yaml` |

4. Put the real addresses into `known_cars` and `loco_mac` (`train25.yaml`) and `brain_mac` (the locomotive's file). Flash those two again.
5. Add the brain to Home Assistant with the ESPHome integration. The key is `garden_train_brain_1_api_key`. Install at least [`train_heartbeat.yaml`](home-assistant.md), or the train stops with code 3.

If you rename a file or a car, keep the names in the Home Assistant files in step: every entity begins with the name of the brain, `train25_`.

## Pairing

Switch the whole train on and press **Pair whole train**. After about half a minute all cars are connected. They remember it. "Cars" shows the progress and the reason if something is refused. To start over: **Forget all cars**, then pair again. Pairing one by one works too: Pair front car, Pair next car, Pair last car.

Then check every lamp and hold a card under each reader.

The locomotive's board is not paired. It only needs the two addresses.

## Updates over Wi-Fi

- **Brain:** only with Run off. The update turns the motor off (code 10).
- **Cars:** their Wi-Fi is normally off. Set "Car to update" to the place in `known_cars` (1 = battery car, 2 = tender, 3 = boxcar, 4 = caboose), press "Car Wi-Fi on for update" ("Car Wi-Fi On" on my dashboard), then install within 10 minutes. Don't drive until the car is back: it restarts at the end of the window.
- **Locomotive:** the button "Loco Wi-Fi on for update" ("Locomotive Wi-Fi On" on my dashboard).
- **After any update, leave the train on for two minutes.** Before that, a board may go back to its old firmware.
- A board that fails to boot several times in a row starts in safe mode with Wi-Fi on, so you don't need USB.

The updates of the cars have no password. If 10 minutes of open updates on your network worry you, add one in `garden-train/car-wifi-monitor.yaml`, and the key to `secrets.yaml`:

  ```yaml
  ota:
    - platform: esphome
      password: !secret garden_train_car_ota_password
  ```
