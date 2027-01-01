# Test results

One train, one oval, one week: December 25 to 31, 2026. The long version with the stories is on the blog: [Testing a Self-Driving G Scale Train](https://6677line.blogspot.com/2026/12/testing-self-driving-g-scale-train-5700.html).

| | |
|---|---|
| Laps | about 5,780 of 22.4 ft, 24.5 miles |
| Motor running | 35 hours |
| Card passes counted | 93,150, of which 253 missed, never the same card by both readers in one lap |
| Derailments | 23, two of them since December 28 |
| Temperature | about 50 to 68 °F |

## Speeds

Cruise control, speeds and volts are averages:

| ft/s | V at the motor | s per lap | stays within, 19 of 20 readings | cards missed, per single reader |
|---|---|---|---|---|
| 0.23 | 3.2 | 97 | 4.0 % | 0 of 3,696 |
| 0.40 | 4.0 | 56 | 2.8 % | 0 of 3,117 |
| 0.55 | 4.8 | 41 | 2.1 % | 0 of 4,801 |
| 0.86 | 6.3 | 26 | 1.4 % | 0 of 4,802 |
| 1.1 | 7.9 | 20 | 1.4 % | 0 of 6,474 |
| 1.4 | 9.5 | 16 | 1.6 % | 0 of 5,998 |
| 1.7 | 11.1 | 13 | 1.7 % | 2 of 6,010 |
| 2.0 | 12.7 | 11 | 2.0 % | 6 of 6,483 |
| 2.5 | 15.8 | 9 | 2.5 % | 162 of 4,966 |

The last column is from all laps with the twelve cards, with and without cruise control. Laps at fixed voltage, with power and speed per section of the track: [data](../data/README.md).

## Derailments

21 in the first three days, mostly at slow speeds and at the end of a turn. Then I moved the track off a crack in the floor. In the 4,200 laps after that it happened two more times, both on days when I had lifted or bumped the track.

Since the train watches for them, it has derailed 18 times and noticed all 18:

| What noticed it | |
|---|---|
| Front reader timeout | 14 |
| Too slow between two cards | 3 |
| No card at either reader for too long | 1 |

With today's cruise control it has only derailed at 1.1 ft/s or slower. For faster speeds I have only simulations.

## Stopping

Nine test stops with glued cards, all within about a quarter of an inch. Slow-down card 5.1 ft before the target, crawl at 4.8 V.

## Safety stops

See the last column of the [table](safety-stops.md). Never tried on hardware: battery too hot, over-current, driver fault, supply sag. Only simulated: jammed motor, missing sensor.

## The last day, December 31

| Test | Result |
|---|---|
| Run with the charging cable in, twice | refused |
| Caboose unplugged, then Run | refused, "car 4 silent" |
| Caboose silenced while driving at 1.1 ft/s | stopped after 6 s; motor off 2.7 s after it began to slow down |
| Run, Emergency stop during the cable check, Resume | stayed where it was |
| Emergency stop at 1.1 ft/s, then Resume | motor off in less than a second, didn't start again |
| Home Assistant silent while driving, then back | stopped after 5 s, didn't start again |
| 5 laps each at 0.55, 1.1, 1.7, 2.5 ft/s | 40.5, 20.4, 13.2, 8.9 s per lap; expected 40.7, 20.4, 13.1, 8.9 |
| Stops at both places, standing start and from driving | all on the card |
| Demo | 10 laps, then parked |

## On a computer

The logic runs on a PC against simulated hardware. What the programs in [`tests/`](../tests/README.md) printed on January 1, 2027, with exactly the files in this repository:

| Test | Checks | Failed |
|---|---|---|
| Whole brain program on a simulated train | 75 | 1, known: a motor jammed at 40 % (6.3 V) goes unnoticed if it has 4 Ω. Mine has 3.05 Ω |
| Cruise control by motor speed, with drag and wheel slip at several speeds | 106 | 0 |
| Missing motor sensor, typing errors in the card and lap lists | 19 | 0 |
| The corrections of January 1, 2027 (see the [changelog](../CHANGELOG.md)) | 24 | 0 |
| Older cruise control, demo, stopping on a card | all | 0 |
| Derailment detector, one recorded day played back | 2,618 card readings | both real derailments found, no false alarm. With the cards up to 2 inches away from their place in the list still none, from 3 inches on a few |
| Charging rules in a real Home Assistant core | 90 | 0 |

## What this does not prove

- It was one train on one small, nearly level oval indoors. No hills, rain, real cold or second train.
- The last safety stops were at 1.1 ft/s. At higher speeds the train needs more track to stop.
- On December 28 the Main board lost its Wi-Fi while driving. The train stopped as it should, but I had to power-cycle it, and I don't know why.
- If Home Assistant is down during a charge, nobody switches the charger off.
