# Firmware

ESPHome configurations for the six boards of one train (seven files: the locomotive has two to choose from). Step by step: [installation](../docs/installation.md). Every setting: [configuration](../docs/configuration.md). What each header does: [architecture](../docs/architecture.md#firmware-structure).

```
cp secrets.example.yaml secrets.yaml     # fill it in, never publish it
esphome compile train25.yaml
```

- **`train25.yaml` is the file you change.** The other `train25-*.yaml` files are one per board and very short.
- `garden-train-car-wifi.yaml` is included by every car. Don't install it by itself.
- MAC addresses are made up (`AA:BB:CC:00:00:0x`), keys and passwords are examples.
- Comments say where a number comes from and when it was measured. Many of them belong to this one locomotive and this one oval.

ESPHome 2026.12.1 or newer, ESP-IDF framework. Compiled with 2026.12.1 from an empty folder on December 31, 2026, and January 1, 2027.
