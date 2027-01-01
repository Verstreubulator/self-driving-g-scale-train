// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// The whole brain program (brain_logic.h) on a PC, with a simulated oval, motor, motor driver, battery, readers and
// radio.
#ifndef ALERT
#define ALERT 2.0f  // motor_alert_a and motor_stall_a as in train25.yaml
#define STALL 2.0f
#endif
#include <bits/stdc++.h>
uint64_t SIM_US = 0;
bool SIM_LOG = false;
int SIM_FLT = 1;
#define private public
#include "brain_logic.h"
#undef private
using namespace train;
static const uint32_t CARD[6] = {5660035, 5610768, 5610773, 5586368, 5610733, 5610738};
static const double AT[6] = {0, 2.6, 8.2, 11.2, 13.8, 19.4};
static const double LAP = 22.4;
struct Sim {
  Brain b;
  esphome::output::FloatOutput pwm;
  esphome::output::BinaryOutput dir, slp;
  esphome::i2c::I2CBus bus;
  esphome::switch_::Switch run;
  esphome::text::Text st;
  esphome::text_sensor::TextSensor why, f, r;
  double x = 11.25, v = 0, odo = 0, bat = 24.0, rear = 12.0, ohm = 3.0, factor = 1, late = 0.03, true_fps = 0, est = 0,
         maxV = 0;
  bool jam = false, front_ok = true, rear_ok = true;
  double full = 15.84;
  uint32_t dead = 0;
  LapTable truth;
  std::mt19937 rng{7};
  std::vector<std::tuple<double, int, uint32_t, double>> radio;
  uint64_t t0;
  Sim(const char *laps = "56.8:17.9,68.2:14.7,73.9:13.7,85.2:11.1,95.5:9.9,100:9.3", bool cards = true,
      double full_v = 15.84, double max_v = 18) {
    SIM_US += 10000000;
    t0 = SIM_US;
    full = full_v;
    truth.set("56.8:17.9,68.2:14.7,73.9:13.7,85.2:11.1,95.5:9.9,100:9.3");
    b.bind(1, &pwm, &dir, &slp, (gpio_num_t)1, (gpio_num_t)2, (gpio_num_t)3, &bus, &run, &st, &why, &f, &r);
    run.cb = [this](bool on) { b.set_run(on); };
    b.set_limits(19.8, 55, 4.5, ALERT, STALL);
    b.set_max(100);
    b.set_accel(10);
    b.set_decel(10);
    b.set_tag_timeout(10);
    b.set_station_cards(StationStop::CHARGING, "5586368", "5610768", "5610738");
    b.set_station_cards(StationStop::MAINTENANCE, "5660035", "5610733", "5610773");
    b.set_crawl(36);
    b.set_throttle(60);
    b.set_full_v(full_v);
    b.set_motor_max_v(max_v);
    b.set_lap_times(laps);
    b.set_track(cards ? "5660035:0,5610768:2.6,5610773:8.2,5586368:11.2,5610733:13.8,5610738:19.4" : "",
                cards ? 22.4 : 0);
    b.set_derail_stop(true);
    b.set_cruise(true);
    b.set_demo_first(74, 5);
    b.set_demo_second(85, 5);
    b.set_check_cars(true);
    b.set_stop_ha_lost(true);
    b.set_require_tags(false);
    b.roster_.count = 4;
    b.roster_.has_last = 1;
    b.setup();
    b.roster_.count = 4;
    b.roster_.has_last = 1;
    b.set_pack_temp(20);
    go(5);
  }
  uint8_t code() const { return b.stop_code_; }
  void step() {
    SIM_US += 20000;
    double t = SIM_US / 1e6;
    uint64_t n = SIM_US / 20000;
    const double dt = 0.02;
    b.tick();
    double duty = slp.on ? std::min(1.0f, pwm.level) : 0, want = duty * bat;
    maxV = std::max(maxV, want);
    // motor: volts = I * ohm + ke * speed; the driver limits I to 3.6 A by chopping (the real duty falls)
    double ke = (15.84 - 0.8 * 3) / (22.4 / 9.3), real = duty, I = 0;
    double pct = want / 15.84 * 100, ls = truth.lap_any_s(pct);
    double goal = ls > 0 ? LAP / ls * factor : 0;
    if (jam) goal = 0, v = 0;
    v += (goal - v) * std::min(1.0, dt / 0.5);
    I = jam ? want / ohm : (want > 0.1 ? std::max(0.0, 0.8 + (goal - v) * ke / ohm) : 0);
    (void)ke;
    if (I > 3.6) {
      I = 3.6;
      real = jam ? I * ohm / bat : duty;
    }
    double supply = real * I;
    if (duty > 0.2) est = supply / duty;
    double a = x;
    x += v * dt;
    odo += v * dt;
    for (int k = 0; k < 6; k++)
      for (int rd = 0; rd < 2; rd++) {
        if (!(rd ? rear_ok : front_ok) || CARD[k] == dead) continue;
        double p = AT[k] + (rd ? rear : 0);
        double u = a - p, w = x - p;
        u -= floor(u / LAP) * LAP;
        w -= floor(w / LAP) * LAP;
        if (w < u && v > 0) radio.push_back({t + late + (rng() % 40) / 1000.0, rd, CARD[k], t});
      }
    for (size_t i = 0; i < radio.size();)
      if (std::get<0>(radio[i]) <= t) {
        auto [at, rd, c, seen] = radio[i];
        radio.erase(radio.begin() + i);
        b.handle_tag_(rd ? 3 : 0, c, (uint32_t)((t - seen) * 1e6), 40);
      } else
        i++;
    if (n % 50 == 0) {
      b.set_pack_v(bat);
      b.set_pack_i(0.16 + supply);
    }
    if (n % 12 == 0) {
      b.set_motor_v(bat - 0.1);
      b.set_motor_i(supply);
    }
    if (n % 500 == 0) b.set_pack_temp(20);
    if (n % 100 == 0) {
      b.ha_heartbeat();
      for (int i = 0; i < 4; i++) b.cars_[i].last_heard_ms = esphome::millis();
    }
  }
  void go(double s) {
    for (int i = 0; i < s * 50; i++) step();
  }
  double until(std::function<bool()> f, double max) {
    for (int i = 0; i < max * 50; i++) {
      step();
      if (f()) return i / 50.0;
    }
    return -1;
  }
  bool still() const { return v < 0.02 && !run.state; }
  double off(double at) const {
    double d = x - at;
    d -= round(d / LAP) * LAP;
    return d;
  }
  void demo() {
    b.set_pack_temp(20);
    if (b.demo_start()) run.turn_on();
  }
};
static int bad = 0;
static void say(const char *n, bool ok, const char *f, ...) {
  char s[300];
  va_list a;
  va_start(a, f);
  vsnprintf(s, 300, f, a);
  va_end(a);
  printf("%s  %-52s %s\n", ok ? "PASS" : "FAIL", n, s);
  bad += !ok;
}
int main(int c, char **v) {
  SIM_LOG = c > 1;
  {
    Sim s;
    s.demo();
    double t = s.until([&] { return s.still(); }, 400);
    say("demo, 10 laps", t > 0 && fabs(s.off(11.2)) < 0.5 && s.code() == 0,
        "%.0f s, %.1f laps, %.2f ft from the card, code %d", t, s.odo / LAP, s.off(11.2), s.code());
  }
  for (double k : {0.9, 0.85, 0.8, 0.7}) {
    Sim s;
    s.factor = k;
    s.demo();
    double t = s.until([&] { return s.still() || (s.code() && s.v < 0.02); }, 600);
    char n[60];
    snprintf(n, 60, "demo, train always %.0f %% of its normal speed", k * 100);
    say(n, t > 0, "%s, %.1f laps, code %d", t > 0 ? "ended" : "STILL RUNNING after 600 s", s.odo / LAP, s.code());
  }
  {
    Sim s;
    s.demo();
    s.go(70);
    s.b.set_demo_first(74, 1);
    s.b.set_demo_second(85, 1);
    double t = s.until([&] { return s.still(); }, 500);
    say("demo, laps lowered while it runs", t > 0 && s.code() == 0, "%s, %.1f laps", t > 0 ? "ended" : "STILL RUNNING",
        s.odo / LAP);
  }
  {
    Sim s;
    s.demo();
    s.go(40);
    s.front_ok = false;
    double t = s.until([&] { return s.code() != 0 && s.v < 0.02; }, 500);
    say("demo, front reader dies", t > 0 && t < 40, "%s after %.0f s, code %d", t > 0 ? "stopped" : "STILL RUNNING", t,
        s.code());
  }
  {
    Sim s;
    s.run.turn_on();
    s.go(40);
    s.front_ok = false;
    s.b.station_go(StationStop::CHARGING);
    double t = s.until([&] { return s.code() != 0 && s.v < 0.02; }, 500);
    say("stop at charging point, front reader dead", t > 0 && t < 40, "%s after %.0f s, code %d",
        t > 0 ? "stopped" : "STILL RUNNING", t, s.code());
  }
  {
    Sim s;
    s.demo();
    s.until([&] { return s.b.demo_.lap() == 9 && s.off(8.5) > 0 && s.off(8.5) < 1; }, 400);
    s.b.station_go(StationStop::MAINTENANCE);
    double t = s.until([&] { return s.still(); }, 200);
    say("demo, sent to the maintenance point", t > 0 && fabs(s.off(0)) < 0.5,
        "%.2f ft from the maintenance card, %.2f ft from the charging card", s.off(0), s.off(11.2));
  }
  for (double p : {40., 60., 100.})
    for (double o : {2.5, 3., 4.}) {
      Sim s("", false);
      s.ohm = o;
      s.b.set_throttle(p);
      s.run.turn_on();
      s.go(14);
      s.jam = true;
      double t = s.until([&] { return s.code() != 0; }, 60);
      char n[60];
      snprintf(n, 60, "wheels locked at %.0f %%, no cards, motor %.1f ohm", p, o);
      say(n, t > 0 && t < 5 && s.code() == 9, "%s, estimate %.1f A",
          t > 0 ? (std::to_string(t).substr(0, 3) + " s").c_str() : "NOT NOTICED in 60 s", s.est);
    }
  {
    Sim s;
    s.b.set_throttle(100);
    s.run.turn_on();
    s.go(600);
    say("30+ laps at 100 %, cruise on", s.code() == 0 && s.odo > 30 * LAP, "%.0f laps, code %d", s.odo / LAP, s.code());
  }
  {
    Sim s;
    for (int i = 0; i < 12; i++) {
      s.b.set_throttle(i % 2 ? 100 : 45);
      s.run.turn_on();
      s.go(25);
      s.run.turn_off();
      s.go(14);
    }
    say("12 starts and stops", s.code() == 0, "code %d", s.code());
  }
  {
    Sim s;
    s.b.set_throttle(80);
    s.run.turn_on();
    s.go(150);
    double o = s.odo;
    s.factor = 0.55;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("derailed: suddenly half the speed", t > 0 && s.odo - o < 14, "stopped after %.1f s and %.1f ft, code %d", t,
        s.odo - o, s.code());
  }
  {
    Sim s;
    s.b.set_throttle(80);
    s.run.turn_on();
    s.go(150);
    s.factor = 0;
    s.v = 0;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("derailed: stuck, wheels spinning", t > 0 && t < 12, "stopped after %.1f s, code %d", t, s.code());
  }
  for (double l : {0.5, 0.8, 1.0, 1.5}) {
    Sim s;
    s.b.set_throttle(100);
    s.run.turn_on();
    s.go(120);
    int k = 0;
    bool ok = true;
    for (int i = 0; i < 12 && ok; i++) {
      s.late = l;
      s.go(1.7);
      s.late = 0.03;
      s.go(7);
      ok = s.code() == 0;
      k++;
    }
    char n[60];
    snprintf(n, 60, "radio reports up to %.1f s late now and then", l);
    say(n, ok, "code %d after %d", s.code(), k);
  }
  {
    Sim s;
    s.b.set_throttle(80);
    s.late = 1.0;
    s.run.turn_on();
    s.go(150);
    bool ok = s.code() == 0;
    s.factor = 0.55;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("radio always 1 s late, then derailed", ok && t > 0 && t < 15, "before: code %d; then stopped after %.1f s",
        ok ? 0 : s.code(), t);
  }
  for (double w : {22., 25., 30., 36., 50.})
    for (double p : {40., 74., 100.}) {
      Sim s;
      s.b.set_crawl(w);
      s.b.set_throttle(p);
      s.run.turn_on();
      s.go(40);
      s.b.station_go(StationStop::CHARGING);
      double t = s.until([&] { return s.still(); }, 200);
      char n[60];
      snprintf(n, 60, "station stop from %.0f %%, crawl %.0f %%", p, w);
      say(n, t > 0 && fabs(s.off(11.2)) < (w > 40 ? 1.0 : 0.6) && s.code() == 0, "%.2f ft past the card", s.off(11.2));
    }
  {
    Sim s;
    s.run.turn_on();
    s.go(20);
    s.b.set_stop_at_tag("5610733");
    s.until([&] { return s.b.hold_ && s.v < 0.02; }, 60);
    s.b.resume();
    double o = s.odo;
    s.go(10);
    say("held at a card, Resume pressed", s.odo - o < 0.1, "moved %.1f ft", s.odo - o);
  }
  {
    Sim s;
    s.run.turn_on();
    s.go(20);
    s.b.set_stop_at_tag("5610733");
    s.until([&] { return s.b.hold_ && s.v < 0.02; }, 60);
    s.b.station_go(StationStop::CHARGING);
    if (!s.run.state) s.run.turn_on();
    double t = s.until([&] { return s.still(); }, 120);
    say("held at a card, then sent to the charging point", t > 0 && fabs(s.off(11.2)) < 0.6, "%s",
        t > 0 ? "arrived" : "NEVER MOVED");
  }
  {
    Sim s("56.8:17.9,100:9.3", true, 18, 12);
    s.b.set_throttle(100);
    s.run.turn_on();
    s.go(40);
    say("motor_max_v 12, full_speed_v left at 18", s.maxV < 12.2, "the motor got %.1f V", s.maxV);
  }
  {
    Sim s;
    s.b.set_throttle(100);
    s.run.turn_on();
    s.go(300);
    say("full speed with cruise: never above 18 V", s.maxV < 18.1, "highest %.1f V", s.maxV);
  }
  for (double m : {1., 40., 100.}) {
    Sim s;
    s.b.set_throttle(60);
    s.run.turn_on();
    s.go(m * 60);
    s.b.flt_edge_us_ = (uint32_t)SIM_US;
    s.b.flt_edge_ = true;
    s.go(0.5);
    char n[60];
    snprintf(n, 60, "short driver fault after %.0f min of driving", m);
    say(n, s.code() != 0 && s.code() >= 20, "code %d", s.code());
  }
  for (int two = 0; two < 2; two++) {
    Sim s;
    s.dead = 5586368;
    if (two) s.b.set_derail_stop(false);
    s.demo();
    double t = s.until([&] { return s.still() || (s.code() && s.v < 0.02); }, 900);
    say(two ? "demo, charging-point card dead, derail stop off" : "demo, charging-point card dead", t > 0 && t < 120,
        "%s after %.0f s, %.1f laps, code %d", t > 0 ? "stopped" : "STILL RUNNING", t, s.odo / LAP, s.code());
  }
  for (int d = 0; d < 6; d++)
    if (CARD[d] != 5586368) {
      Sim s;
      s.dead = CARD[d];
      s.demo();
      double t = s.until([&] { return s.still() || (s.code() && s.v < 0.02); }, 600);
      char n[60];
      snprintf(n, 60, "demo, card at %.1f ft dead", AT[d]);
      say(n, t > 0, "code %d, %.1f laps, %.2f ft from the card", s.code(), s.odo / LAP, s.off(11.2));
    }
  {
    Sim s;
    s.x = 13.8;
    s.demo();
    for (int i = 0; i < 8; i++) {
      s.b.handle_tag_(0, 5610733, 0, 40);
      s.go(1);
    }
    double t = s.until([&] { return s.still() || s.code(); }, 400);
    say("demo starts at the edge of another card", t > 0 && s.code() == 0, "code %d, %.1f laps", s.code(), s.odo / LAP);
  }
  // "Stop if the front reader is silent" ON: slow driving is no fault, a dead reader is noticed at every speed
  for (double p : {22., 25., 28., 30., 33., 36., 40., 50., 74., 100.}) {
    Sim s;
    s.b.set_require_tags(true);
    s.b.set_throttle(p);
    s.run.turn_on();
    s.go(400);
    char n[70];
    snprintf(n, 70, "front-reader stop on, driving at %.0f %%", p);
    say(n, s.code() == 0 && s.odo > LAP, "code %d, %.1f laps", s.code(), s.odo / LAP);
  }
  for (double p : {25., 36., 50., 74., 100.}) {
    Sim s;
    s.b.set_require_tags(true);
    s.b.set_derail_stop(false);
    s.b.set_throttle(p);
    s.run.turn_on();
    s.go(150);
    bool ok = s.code() == 0;
    double o = s.odo;
    s.front_ok = false;
    double t = s.until([&] { return s.code() != 0; }, 300);
    char n[70];
    snprintf(n, 70, "front reader dies at %.0f %%", p);
    say(n, ok && t > 0 && (s.odo - o < 1.2 * LAP), "stopped after %.0f s, %.1f ft, code %d", t, s.odo - o, s.code());
  }
  {
    Sim s("", false);
    s.b.set_require_tags(true);
    s.b.set_throttle(60);
    s.run.turn_on();
    s.go(60);
    s.front_ok = false;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("front reader dies, no lap times given", t > 0 && t < 10.5, "after %.1f s, code %d", t, s.code());
  }
  SIM_US = 4294967296000ull - 70000000ull;  // the clock starts again at 0 after 49.7 days
  {
    Sim s;
    s.run.turn_on();
    s.go(30);
    s.run.turn_off();
    s.go(60);
    s.demo();
    s.go(20);
    say("clock starts again at 0, then a demo", s.code() == 0 && s.odo > 40, "code %d, %.1f laps", s.code(),
        s.odo / LAP);
  }
  SIM_US = 4294967296000ull - 60000000ull;
  {
    Sim s;
    s.b.set_throttle(80);
    s.run.turn_on();
    s.go(150);
    bool ok = s.code() == 0;
    s.b.station_go(StationStop::CHARGING);
    s.front_ok = false;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("clock starts again at 0 while driving, reader dies", ok && t > 0 && t < 40,
        "before: ok %d; stopped after %.0f s, code %d", ok, t, s.code());
  }
  printf("%d failed\n", bad);
  return bad != 0;
}
