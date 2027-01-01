# Changelog

## 1.0.2, January 2027

- The small orange LEDs on the car and locomotive boards stay dark while the train runs, so no window glows by itself. They are lit while it stands, and they blink when a board has no Main board. The light message got one more value at its end for this. Old and new boards still understand each other.

## 1.0.1, January 2027

Found while going through everything once more:

- Cruise control switched off while parked, or track speed set to 0, could mean full speed at the next Run if the throttle was at 100 %. It now keeps the speed the train would have had.
- Home Assistant took a train that came back from a Wi-Fi dropout for a press of Run. After Resume it could drive off by itself.
- A forgotten charging cable locked the charger even after the next drive. The reason of a lock was sometimes overwritten.
- After a restart of Home Assistant, a low battery or a stuck charger plug was not reported again if that message had ever been sent before.
- No more false "front reader silent" when Throttle 0 slows the train gently. Lights at 5 or 10 % are no longer dark. A card listed twice is refused. Silent cars no longer count in "lowest voltage".
- The derailment replay test can fail now; before, it only printed its result. The workflow also compiles three of the boards.
- Corrections in the documents: current, run time, pull-downs, when "no card" stops the train.

## 1.0, January 2027

First public version: the state of train #25 on December 31, 2026, after its last test drives.

Added on January 1, 2027: `train25-brgs25-loco-car-board.yaml`, a Car board in place of the hand-wired lamp board in the locomotive. It compiles and has never run in a locomotive.

Board versions: Main board v3, Car board v3, Reader board v3.
