// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// The program fixes of 1 Jan 2027: each of these was wrong before
#include "sim_brain_part.h"
#define CHARGING_CARD 5586368
int main() {
#ifndef OLD
  // Parked with cruise control at 1.1 ft/s and the Throttle at 100 %: cruise control off must not mean full speed (the yaml does the same)
  for (bool driving : {false, true}) {
    Sim s;
    s.b.set_motor_model(3.05, 5.41);
    s.b.set_min_run(50);
    s.b.set_track_speed(1.1);
    s.b.set_throttle(100);
    if (driving) s.run.turn_on(), s.go(40);
    float t = s.b.throttle_instead();
    if (t > 0 && 100 > t + 1) s.b.set_throttle(roundf(t));
    s.b.set_cruise(false);
    if (!driving) s.run.turn_on();
    s.go(40);
    say(driving ? "cruise control off while driving" : "cruise control off while parked, then Run", s.v > 0.8 && s.v < 1.4,
        "Throttle %.0f %%, %.2f ft/s", t, s.v);
  }
  {
    Sim s;
    s.b.set_throttle(70);
    say("no track speed set: the Throttle is left alone", s.b.throttle_instead() == 0, "%.0f", s.b.throttle_instead());
  }
#endif
  for (float level : {0.0f, 0.05f, 0.1f, 0.15f, 0.5f, 1.0f}) {
    Sim s;
    float g = powf(level, 2.8f);
    s.b.set_lamps(g), s.b.set_headlight(g), s.b.set_cab_light(g), s.b.set_end_level(level);
    bool on = s.b.lamps_ && s.b.headlight_ && s.b.cab_light_ && s.b.end_level_;
    say("a light at a low level is not dark", on == (level > 0), "%.0f %%: %d of 255", level * 100, s.b.lamps_);
  }
  // Throttle 0 and a gentle deceleration: no reader stop on the way
  int stops = 0;
  for (int k = 0; k < 30; k++) {
    Sim s;
    s.b.set_require_tags(true);
    s.b.set_tag_timeout(7);
    s.b.set_decel(2);
    s.run.turn_on();
    s.go(40 + k * 0.7);
    s.b.set_throttle(0);
    s.go(60);
    stops += s.code() != 0;
  }
  say("Throttle 0 with a slow deceleration, 30 times", stops == 0, "%d false stops", stops);
  // 25 days parked: the cards count again at once
  {
    Sim s;
    s.b.set_throttle(60);
    s.run.turn_on();
    s.go(40);
    s.run.turn_off();
    s.go(10);
    SIM_US += 25ull * 86400 * 1000000;
    s.b.last_api_ms_ = esphome::millis();
    s.go(10);
    double odo = s.b.odo_.ft, x = s.odo;
    s.run.turn_on();
    s.go(60);
    say("25 days parked, then driving: the cards count", s.b.odo_.ft - odo > 0.8 * (s.odo - x) && s.odo - x > 20,
        "%.0f of %.0f ft counted, code %d", s.b.odo_.ft - odo, s.odo - x, s.code());
  }
  // Standing on the charging card: it is read once more at the start, and that is no lap
  {
    Sim s;
    auto card = [&] { s.b.handle_tag_(0, CHARGING_CARD, 20000, 40); };
    s.front_ok = false;
    card();
    s.run.turn_on();
    s.go(1);
    card();
    s.go(1);
    card();
    say("the card it stands on read again at the start", std::isnan(s.b.lap_s()), "lap time %.1f s", s.b.lap_s());
    Sim t;
    t.b.set_throttle(60);
    t.run.turn_on();
    t.go(80);
    say("a real lap is still timed", t.b.lap_s() > 10 && t.b.lap_s() < 30, "%.1f s", t.b.lap_s());
  }
  {
    Sim s;
    for (int i = 0; i < 4; i++) s.b.cars_[i].carline_mv = i == 2 ? 9000 : 23000, s.b.cars_[i].lights_ma = i == 2 ? 400 : 100;
    s.b.cars_[2].last_heard_ms = esphome::millis() - 20000;
    say("a silent car's last values don't count", s.b.lowest_carline_v() == 23 && s.b.highest_car_lights_ma() == 100, "%.1f V, %.0f mA",
        s.b.lowest_carline_v(), s.b.highest_car_lights_ma());
    s.b.update_car(3);
    say("Wi-Fi for a silent car is refused", s.b.roster_text().find("refused") != std::string::npos, "%s", s.b.pair_note_.c_str());
    s.b.update_car(1);
    bool told = s.b.roster_text().find("told to") != std::string::npos;
    s.go(590);
    bool still = s.b.roster_text().find("told to") != std::string::npos;
    s.go(20);
    say("the note about it goes after 10 minutes", told && still && s.b.roster_text().find("told to") == std::string::npos, "");
  }
  // "Dim reader cars" off: any level = on
  for (float level : {0.0f, 0.1f, 0.6f, 1.0f}) {
    Sim s;
    s.b.set_dim_readers(false);
    s.b.set_lamps(powf(level, 2.8f));
    s.go(1);
    s.b.send_lights_(0);
    auto *l = (Lights *) esphome::espnow::NOW.last.data();
    say("reader cars not dimmed: on at any level", l->lamp[3] == (level > 0 ? 255 : 0), "%.0f %%: %d", level * 100, l->lamp[3]);
  }
  // The cars' own LEDs: dark while Run is on, back after Run off and after a safety stop; old and new messages both work
  {
    auto last = [](Sim &s) { s.b.send_lights_(0); return *(LightsRun *) esphome::espnow::NOW.last.data(); };
    Sim s;
    s.go(5);
    uint8_t before = last(s).running; uint16_t v0 = s.b.lights_ver_;
    s.b.set_throttle(60); s.b.set_run(true); s.go(3);
    uint8_t run = last(s).running; uint16_t v1 = s.b.lights_ver_;
    s.go(20); uint16_t v2 = s.b.lights_ver_;
    s.b.set_run(false); s.go(15);
    uint8_t after = last(s).running; uint16_t v3 = s.b.lights_ver_;
    say("LEDs: lit, dark while running, lit again", before == 0 && run == 1 && after == 0, "%d %d %d", before, run, after);
    say("one message per change, none in between", (uint16_t)(v1 - v0) == 1 && v2 == v1 && (uint16_t)(v3 - v2) == 1, "%u %u %u %u", v0, v1, v2, v3);
    LightsRun m{}; fill_header(m.l.h, MSG_LIGHTS);
    say("old short and new long message accepted", check_frame((uint8_t *) &m, sizeof(Lights)) == MSG_LIGHTS && check_frame((uint8_t *) &m, sizeof(LightsRun)) == MSG_LIGHTS, "");
  }
  {
    Sim s;
    s.b.set_throttle(60); s.b.set_run(true); s.go(5);
    s.b.latched_ = true; s.go(1);
    s.b.send_lights_(0);
    say("LEDs back on after a safety stop", ((LightsRun *) esphome::espnow::NOW.last.data())->running == 0, "");
  }
  printf("%d failed\n", bad);
  return bad;
}
