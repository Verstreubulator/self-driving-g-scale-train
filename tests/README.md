# Tests

## On a PC, no hardware

The control headers are plain C++. `brain_logic.h` needs a few ESPHome and ESP-IDF calls, which `host/stub/` replaces.

```
cd tests/host
make -j       # builds and runs everything, half a minute or less
make sim_brain
```

Needs `make` and a C++20 compiler. I use g++ 13 on Ubuntu 24.04.

| Program | What it does |
|---|---|
| `sim_brain.cpp` | The complete brain program with a simulated oval, motor, driver, battery, readers and radio: demo, stops, dead readers, silent cars, jams, a clock that overflows |
| `test_speed_hold.cpp` | Cruise control inside the complete brain: accuracy on hills, a cold and a warm motor, noisy readings, drag and wheel slip after a derailment |
| `test_faults.cpp` | A silent motor sensor, typing errors in the lists |
| `test_audit.cpp` | The faults found and corrected on January 1, 2027, and the small LEDs going dark while the train runs |
| `test_station.cpp`, `test_demo.cpp`, `test_cruise.cpp` | Stopping on a card, demo, the older cruise control |
| `test_derail_replay.cpp` | Plays `day-26dec.csv`, a recorded day with two real derailments, through the detector, also with card positions that are wrong on purpose |

**One check in `sim_brain` fails, and that is known:** with the wheels locked at 40 % (6.3 V), a motor of 4 Ω doesn't draw enough current to be recognized as jammed. The motor in this train has 3.05 Ω. The Makefile accepts exactly this one.

The simulator has the forces and the motor of #25 on my oval in it, with an older layout of six cards. The twelve cards in `train25.yaml` are not tested here. It is good at finding logic errors. It doesn't prove anything about another train.

`day-26dec.csv`: `milliseconds,kind,value`. F and R are cards at the front and rear reader, V is the motor voltage, S is a change of the train's status text, and D (motor duty) is not used by the test.

## Charging rules

`home-assistant/test_charging.py` loads `train_charging.yaml` into a real Home Assistant core, with a simulated train, cable and plug, and speeds up time: 90 situations, about a minute.

These run on my own machine and not in the GitHub workflow.

It uses the test helpers from the Home Assistant core repository (`packages/pytest-homeassistant`). In a Python environment with Home Assistant core 2026.12.3 and that package installed from a checkout of the core repository:

```
cd tests/home-assistant
python -m pytest -q -o asyncio_mode=auto test_charging.py
```
