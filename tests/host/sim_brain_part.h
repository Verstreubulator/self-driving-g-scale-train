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
  bool nomotor = false, jam = false, front_ok = true, rear_ok = true;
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
    if (n % 12 == 0 && !nomotor) {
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
