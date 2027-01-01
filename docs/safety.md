# Safety

Please read this before you build anything.

- **The battery is the dangerous part.** A lithium-ion pack can burn if it is overcharged, charged too cold, shorted or crushed. Use a pack with its own protection board, put a fuse close to it, and follow the [charging rules](power-and-charging.md). If it burns, get out and call the fire department. Charge on something that can't burn, with a smoke alarm in the room.
- **My charging numbers fit one battery and one charger.** For any other battery, take the limits from its data sheet.
- **As shipped, the train charges with nobody watching.** After a drive Home Assistant looks for the cable and starts charging by itself. If you want to charge only while you are there, switch off the automation "Train 25 — Charger: look for the cable", and switch Keep Ready off after every charge.
- **The charger's input is mains voltage.** If you aren't comfortable wiring a plug with a proper ground, have somebody do it who is.
- **After a fall or a soaking,** switch the battery off, dry the car and look at the wiring before you charge or drive again.
- **The firmware can stop the train, but this is a hobby project and not a certified safety system.** Don't let it run where it could hurt someone, and don't leave it running with nobody around.
- **The emergency stop only takes the power off the motor.** The train coasts to a stop. On a hill it could roll away.
- **The train's radio is not encrypted.** Somebody nearby could interfere.
- **Nothing is weatherproof.** I have only run it in my garage. Outdoors the boards need a conformal coating, the connectors dielectric grease, and the cables drip loops.
- **Keep the battery away from the rails.** Disconnect the wheel pickups of the locomotive completely, see [locomotive](locomotive.md).
- You build this at your own risk. There is no warranty of any kind.

## What you should be able to do

Solder through-hole parts and wires neatly, crimp small terminals, use a multimeter, and install ESPHome firmware. Check things yourself before you connect a battery: mistakes may still be in here.
