# Cards and track

The train knows its position from 125 kHz RFID cards under the track (EM4100, credit card size, mine are from Gialer).

![A card under the track](images/photo-card.jpg)

- **Cards, not discs.** I first tried 1-inch discs, and the reader missed about two thirds of them. The cards have a larger antenna. (I also moved the capacitors to the reader between the two tests, which probably helped too.)
- **Centered under the ties, long side along the rails.**
- **Fasten every card.** With loose cards my stops were 3½ to 7 inches apart. With glued cards, all nine were within about a quarter of an inch. Hot glue is fine indoors.
- **At least a foot apart.** At 6 inches the middle one of three was missed.
- **Speed:** up to 1.55 ft/s no card was missed. At 2 ft/s each reader missed about 1 in 1,000, at 2.5 ft/s about 1 in 30. In 93,150 passes the two readers never missed the same card in the same lap. Counts per speed and card: [data](../data/README.md).

![Missed cards by speed](images/chart-missed-cards.png)

## My test oval

Two 5-foot straights and half a circle of R1 curves at each end, 22.4 ft around, about 1.2 % slope (calculated from the motor current).

| Card | Place | ft |
|---|---|---|
| 5660035 | South turn, start. **Maintenance point** | 0 |
| 5610768 | South turn, middle | 2.6 |
| 6728264 | South turn, end | 4.1 |
| 5586373 | East straight, start. Slow-down card for charging | 6.1 |
| 5610738 | East straight, middle. Early card for maintenance | 8.2 |
| 6764784 | East straight, end | 9.7 |
| 5586368 | North turn, start. **Charging point** | 11.2 |
| 5610733 | North turn, middle | 13.8 |
| 5660044 | North turn, end | 15.4 |
| 6743324 | West straight, start. Slow-down card for maintenance | 17.3 |
| 5610773 | West straight, middle. Early card for charging | 19.4 |
| 6764777 | West straight, end | 20.9 |
| | Once around | 22.4 |

The readers are 4.2 ft apart.

## Mapping your own track

1. Lay and fasten the cards. Drive slowly over them and write down the numbers that "Front reader tag" shows, in driving order.
2. Measure the distance of each card from the first one along the middle of the track.
3. `track_cards: "number:feet,number:feet,..."`, ascending, up to 128 cards, and `track_lap_ft`.
4. `track_turns: "from-to:0:0,..."` in the same feet. The two numbers after each turn are only used by the older cruise control.
5. Drive laps at a few fixed speeds, cruise control off and the motor warm. "Lap time" is not on my dashboard; look up the entity. It is measured at the charging card, so set `charging_card` first. Put them into `lap_times: "percent:seconds,..."`, at most 8, slowest first, and the length of the lap you measured on into `lap_times_ft`. Keep `lap_times_ft` when you change the track later.

If you forget one of these, the derailment detection and the cruise control work with my oval and not with yours. To stop at a place you need two cards, or three for speeds above 70 %, see [control](control.md#stopping-on-a-card-station_stoph).
