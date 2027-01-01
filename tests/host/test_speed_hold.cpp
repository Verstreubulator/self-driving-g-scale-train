// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Cruise control by speed (speed_hold.h) inside the whole brain program, on the garage oval with the forces measured
// 28-29 Dec 2026.
#include <bits/stdc++.h>
uint64_t SIM_US = 0;
bool SIM_LOG = false;
int SIM_FLT = 1;
#define private public
#include "brain_logic.h"
#undef private
using namespace train;
static const uint32_t CARD[12] = {5660035, 5610768, 6728264, 5586373, 5610738, 6764784,
                                  5586368, 5610733, 5660044, 6743324, 5610773, 6764777};
static const double AT[12] = {0, 2.6, 4.1, 6.1, 8.2, 9.7, 11.2, 13.8, 15.4, 17.3, 19.4, 20.9}, LAP = 22.4, FT = .3048;
static double wrap(double x) {
  return x - floor(x / LAP) * LAP;
}
static double MASS = 16.5, RIP = 0;
static size_t AVG = 4, EVERY = 125;  // kg felt by the motor, amps of ripple with every wheel turn, readings averaged
                                     // (20 ms each), ms between readings
struct Sim {
  Brain b;
  esphome::output::FloatOutput pwm;
  esphome::output::BinaryOutput dir, slp;
  esphome::i2c::I2CBus bus;
  esphome::switch_::Switch run;
  esphome::text::Text st;
  esphome::text_sensor::TextSensor why, f, r;
  double x = 11.25, v = 0, odo = 0, bat = 24, ohm = 3.05, ke = 17.75, stiff = 1, hill = 0, drag = 0, noise = .06,
         maxV = 0, minV = 99, volts = 0, I = 0;
  bool slip = false;
  std::vector<double> avg;
  uint64_t next_i = 0;
  bool rec = false;
  std::vector<double> rows;
  double off[12]{};
  std::mt19937 rng{7};
  std::vector<std::tuple<double, int, uint32_t, double>> radio;
  double lo = 9, hi = 0, sum = 0, sq = 0;
  long cnt = 0;
  std::vector<double> win;
  double wsum = 0;
  Sim(bool hold, double cardoff = .12) {
    SIM_US += 10000000;
    std::uniform_real_distribution<double> u(-cardoff, cardoff);
    for (auto &o : off) o = u(rng);
    b.bind(1, &pwm, &dir, &slp, (gpio_num_t)1, (gpio_num_t)2, (gpio_num_t)3, &bus, &run, &st, &why, &f, &r);
    run.cb = [this](bool on) { b.set_run(on); };
    b.set_limits(19.8, 55, 4.5, 2.0, 2.0);
    b.set_max(100);
    b.set_accel(10);
    b.set_decel(10);
    b.set_tag_timeout(7);
    b.set_station_cards(StationStop::CHARGING, "5586368", "5586373", "5610773");
    b.set_station_cards(StationStop::MAINTENANCE, "5660035", "6743324", "5610738");
    b.set_crawl(30);
    b.set_min_run(0);
    b.set_throttle(50);
    b.set_full_v(15.84);
    b.set_motor_max_v(18);
    b.set_lap_times("30:40.4,40:26.2,50:20.4,60:16.3,70:13.2,80:11.3,90:9.9,100:8.9");
    b.set_track(
        "5660035:0,5610768:2.6,6728264:4.1,5586373:6.1,5610738:8.2,6764784:9.7,5586368:11.2,5610733:13.8,5660044:15.4,"
        "6743324:17.3,5610773:19.4,6764777:20.9",
        22.4);
    b.set_derail_stop(true);
    b.set_motor_model(3.05, 5.41);
    b.set_cruise(hold);
    b.set_check_cars(true);
    b.set_stop_ha_lost(true);
    b.set_require_tags(true);
    b.set_demo_first(74, 2);
    b.set_demo_second(85, 2);
    b.roster_.count = 4;
    b.roster_.has_last = 1;
    b.setup();
    b.roster_.count = 4;
    b.roster_.has_last = 1;
    b.set_pack_temp(20);
    go(5);
  }
  int code() const { return b.stop_code_; }
  static bool turn(double p) {
    p = wrap(p + .5) - .5;
    return p < 5.68 || (p >= 10.7 && p < 16.88);
  }
  static double head(double p) {
    p = wrap(p + .5) - .5;
    if (p < 5.68) return -M_PI * (1 - (p + .5) / 6.18);
    if (p < 10.7) return 0;
    if (p < 16.88) return M_PI * (p - 10.7) / 6.18;
    return M_PI;
  }
  double load() const {  // newtons
    static const double D[6] = {1.9, .65, -.4, -1.75, -3.1, -4.3}, W[6] = {85.5, 40, 42, 40, 40, 40};
    double n = 8.0 * stiff;
    for (int i = 0; i < 6; i++) {
      double w = W[i] * .0283495 * 9.81, h = head(x + D[i]);
      double c = 0;
      for (int k = -3; k <= 3; k++) c += turn(x + D[i] + k * .2) / 7.;
      n += w * c * (i ? .02 : .129) + w * (cos(h) * -.02 + sin(h) * .006);
      if (hill && turn(x + D[i]) && x > 10) n += w * hill;
    }
    return n + drag;
  }
  void step() {
    SIM_US += 20000;
    double t = SIM_US / 1e6;
    uint64_t n = SIM_US / 20000;
    b.tick();
    double duty = slp.on ? std::min(1.0f, pwm.level) : 0;
    volts = duty * bat;
    for (int k = 0; k < 10; k++) {
      I = std::min(3.6, (volts - ke * v) / ohm);
      if (I < 0 && volts <= 0.01) I = 0;
      double F = 17.75 * I - load() - RIP * 17.75 * (sin(x / .586 * 2 * M_PI) + .5 * sin(x / .586 * 4 * M_PI));
      if (v <= 0 && F < 0) {
        v = 0;
        continue;
      }
      v = std::max(0.0, v + F / MASS * .002);
    }
    double real = slip ? 0 : v / FT, a = x;
    x += real * .02;
    odo += real * .02;
    for (int k = 0; k < 12; k++)
      for (int rd = 0; rd < 2; rd++) {
        double p = AT[k] + off[k] + (rd ? 4.2 : 0), u = wrap(a - p), w = wrap(x - p);
        if (w < u && real > 0) radio.push_back({t + .03 + (rng() % 40) / 1000.0, rd, CARD[k], t});
      }
    for (size_t i = 0; i < radio.size();)
      if (std::get<0>(radio[i]) <= t) {
        auto [at, rd, c, seen] = radio[i];
        radio.erase(radio.begin() + i);
        b.handle_tag_(rd ? 3 : 0, c, (uint32_t)((t - seen) * 1e6), 40);
      } else
        i++;
    double supply = (volts * std::max(I, 0.0) * (1 + noise * std::normal_distribution<double>()(rng)) + .43) / bat;
    if (n % 50 == 0) {
      b.set_pack_v(bat);
      b.set_pack_i(.16 + supply);
      b.set_pack_temp(20);
    }
    avg.push_back(supply);
    while (avg.size() > AVG) avg.erase(avg.begin());
    if (SIM_US / 1000 >= next_i) {
      next_i = SIM_US / 1000 + (next_i ? EVERY : 0) - (next_i ? (SIM_US / 1000 - next_i) : 0);
      double m = 0;
      for (double q : avg) m += q;
      b.set_motor_v(bat - .1);
      b.set_motor_i(m / avg.size());
    }
    if (n % 100 == 0) {
      b.ha_heartbeat();
      for (int i = 0; i < 4; i++) b.cars_[i].last_heard_ms = esphome::millis();
    }
    if (v > .01) {
      double s = v / FT;
      win.push_back(s);
      wsum += s;
      size_t w = std::max<size_t>(25, 1.0 / s * 50);
      while (win.size() > w) wsum -= win.front(), win.erase(win.begin());
      if (win.size() == w) lo = std::min(lo, wsum / w), hi = std::max(hi, wsum / w);
      sum += s;
      sq += s * s;
      cnt++;
      if (rec) rows.push_back(s);
      maxV = std::max(maxV, volts);
      minV = std::min(minV, volts);
    }
  }
  void clear() {
    lo = 9;
    hi = sum = sq = 0;
    cnt = 0;
    maxV = 0;
    minV = 99;
    win.clear();
    wsum = 0;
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
  double mean() const { return sum / cnt; }
  double rms() const { return sqrt(std::max(0.0, sq / cnt - mean() * mean())) / mean() * 100; }
  double spread() const { return (hi - lo) / mean() * 100; }
};
static int bad = 0;
static void say(const char *n, bool ok, const char *f, ...) {
  char s[300];
  va_list a;
  va_start(a, f);
  vsnprintf(s, 300, f, a);
  va_end(a);
  printf("%s  %-46s %s\n", ok ? "PASS" : "FAIL", n, s);
  bad += !ok;
}
int main() {
  char n[80];
  if (getenv("RIP")) RIP = atof(getenv("RIP"));
  for (double p : {38., 50., 70., 90.}) {
    Sim s(false);
    s.b.set_throttle(p);
    s.run.turn_on();
    s.go(60);
    s.clear();
    s.go(60);
    printf("----  one voltage, %.0f %%: %.2f-%.2f ft/s, spread %.0f %%, rms %.1f %%\n", p, s.lo, s.hi, s.spread(),
           s.rms());
  }
  struct W {
    const char *n;
    double ohm, ke, stiff, hill;
  };
  for (W w : {W{"as measured", 3.05, 17.75, 1, 0}, W{"hot motor", 3.7, 16.9, .9, 0},
              W{"cold and stiff", 2.8, 18.2, 1.6, 0}, W{"2 % hill", 3.05, 17.75, 1, .02}})
    for (double f : {.6, .85, 1.1, 1.5, 2., 2.3}) {
      Sim s(true);
      s.ohm = w.ohm;
      s.ke = w.ke;
      s.stiff = w.stiff;
      s.hill = w.hill;
      s.b.set_track_speed(f);
      s.run.turn_on();
      s.go(75);
      s.clear();
      s.go(80);
      snprintf(n, 80, "%s, %.2f ft/s", w.n, f);
      say(n, s.code() == 0 && fabs(s.mean() / f - 1) < .03 && s.spread() < 12,
          "mean %.3f, %.2f-%.2f, spread %.0f %%, rms %.1f %%, %.1f-%.1f V, code %d", s.mean(), s.lo, s.hi, s.spread(),
          s.rms(), s.minV, s.maxV, s.code());
    }
  for (double f : {1.1, 2.}) {
    Sim s(true);
    s.b.set_track_speed(f);
    s.run.turn_on();
    s.clear();
    s.go(25);
    snprintf(n, 80, "start to %.1f ft/s", f);
    say(n, s.hi < f * 1.12 && s.code() == 0, "fastest %.2f ft/s, code %d", s.hi, s.code());
  }
  for (double f : {.85, 1.1, 2.})
    for (double d : {6., 9., 12., 18., 25.})
      for (int h = 0; h < 2; h++) {
        Sim s(h);
        if (!h) s.b.set_throttle(s.b.pct_for_(f));
        s.b.set_track_speed(f);
        s.run.turn_on();
        s.go(120);
        s.clear();
        s.drag = d;
        double o = s.odo, t = s.until([&] { return s.code() != 0; }, 90);
        snprintf(n, 80, "%s: %.0f N drag at %.2f ft/s", h ? "speed held" : "one voltage", d, f);
        say(n, true,
            t > 0 ? "stopped after %.1f s, %.1f ft, code %d, up to %.1f V"
                  : "goes on (%.0f; %.0f ft; code %d; up to %.1f V)",
            t, s.odo - o, s.code(), s.maxV);
      }
  for (double f : {.85, 1.1, 2.}) {
    Sim s(true);
    s.b.set_track_speed(f);
    s.run.turn_on();
    s.go(120);
    s.slip = true;
    double t = s.until([&] { return s.code() != 0; }, 60);
    snprintf(n, 80, "derailed, wheels spin, %.2f ft/s", f);
    say(n, t > 0 && t < 14, "stopped after %.1f s, code %d", t, s.code());
  }
  for (double f : {.85, 1.1, 2.}) {
    Sim s(true);
    s.b.set_track_speed(f);
    s.run.turn_on();
    s.go(120);
    s.drag = 500;
    double t = s.until([&] { return s.code() != 0; }, 60);
    snprintf(n, 80, "jammed at %.2f ft/s", f);
    say(n, t > 0 && t < 10, "stopped after %.1f s, code %d", t, s.code());
  }
  for (double f : {.85, 1.1, 1.5, 2., 2.3}) {
    Sim s(true);
    s.b.set_track_speed(f);
    s.run.turn_on();
    s.go(60);
    s.b.station_go(StationStop::CHARGING);
    double t = s.until([&] { return s.v < .005 && !s.run.state; }, 120), d = wrap(s.x - 11.2 + LAP / 2) - LAP / 2;
    snprintf(n, 80, "stop at the charging point from %.2f ft/s", f);
    say(n, t > 0 && fabs(d) < .7 && s.code() == 0, "%.2f ft from the card, code %d", d, s.code());
  }
  {
    Sim s(true);
    s.b.set_track_speed(.85);
    s.run.turn_on();
    bool ok = true;
    for (double f : {.85, 2.3, .85, 1.5, 1.1, 2., .6}) {
      s.b.set_track_speed(f);
      s.go(50);
      ok = ok && s.code() == 0;
    }
    say("speed changed while driving", ok, "code %d", s.code());
  }
  {
    Sim s(true);
    s.b.set_track_speed(1.1);
    s.b.demo_start();
    s.run.turn_on();
    double t = s.until([&] { return s.v < .005 && !s.run.state; }, 200);
    say("demo with a track speed set", t > 0 && s.code() == 0, "%.0f s, code %d", t, s.code());
  }
  {
    Sim s(true);
    s.b.set_track_speed(1.1);
    s.run.turn_on();
    s.go(60);
    s.b.set_cruise(false);
    s.go(30);
    s.b.set_cruise(true);
    s.go(60);
    say("cruise control off and on again", s.code() == 0, "code %d", s.code());
  }
  {
    Sim s(true);
    s.b.set_track_speed(1.1);
    s.run.turn_on();
    s.go(1800);
    s.clear();
    s.go(60);
    say("half an hour", s.code() == 0 && fabs(s.mean() / 1.1 - 1) < .02, "mean %.3f, scale %.3f, code %d", s.mean(),
        s.b.motor_scale(), s.code());
  }
  for (double f : {1.1, 1.6, 2.2}) {
    Sim s(true);
    s.stiff = 1.6;
    s.b.set_track_speed(f);
    s.run.turn_on();
    for (int i = 0; i < 40 && !s.code(); i++) {
      s.go(30);
      s.stiff = std::max(1.0, s.stiff - .02);
      if (i % 8 == 7) {
        s.b.set_track_speed(i % 16 == 7 ? f * .7 : f);
      }
      if (i == 30) s.run.turn_off(), s.go(20), s.run.turn_on();
    }
    snprintf(n, 80, "20 min, warming up, other speeds, a stop: %.1f", f);
    say(n, s.code() == 0, "code %d", s.code());
  }
  for (W w : {W{"as measured", 3.05, 17.75, 1, 0}, W{"hot motor", 3.7, 16.9, .9, 0},
              W{"cold and stiff", 2.8, 18.2, 1.3, 0}, W{"1 % hill", 3.05, 17.75, 1, .01}})
    for (double f : {.23, .4, .55, .7, 1., 2.4, 2.52}) {
      Sim s(true);
      s.ohm = w.ohm;
      s.ke = w.ke;
      s.stiff = w.stiff;
      s.hill = w.hill;
      s.b.set_track_speed(f);
      s.run.turn_on();
      s.go(60 + 60 / f);
      s.clear();
      s.go(120 / f);
      snprintf(n, 80, "all speeds: %s, %.2f ft/s", w.n, f);
      say(n, s.code() == 0 && fabs(s.mean() / f - 1) < .05 && s.spread() < 25,
          "mean %.3f, %.2f-%.2f, spread %.0f %%, %.1f-%.1f V, code %d", s.mean(), s.lo, s.hi, s.spread(), s.minV,
          s.maxV, s.code());
    }
  {
    Sim s(true);
    int nlog = 0;
    s.b.set_odometer(1000, 2);
    s.b.set_motor_log_callback([&](std::string t) {
      nlog += std::count(t.begin(), t.end(), ';');
      if (nlog == 8) printf("      %s\n", t.c_str());
    });
    s.b.set_motor_log(true);
    double o = s.odo;
    s.b.set_track_speed(1.1);
    s.run.turn_on();
    s.go(600);
    double got = s.b.odometer_miles() * 5280 - 1000;
    printf("      driving hours %.4f\n", s.b.driving_hours());
    say("odometer and motor log", fabs(got - (s.odo - o)) < 4 && nlog > 2000, "%.1f ft, really %.1f ft, %d readings",
        got, s.odo - o, nlog);
  }
  for (double nn : {.1, .2, .3}) {
    Sim s(true);
    s.noise = nn;
    s.b.set_track_speed(1.5);
    s.run.turn_on();
    s.go(900);
    snprintf(n, 80, "15 min with %.0f %% noise on the amps", nn * 100);
    say(n, s.code() == 0, "code %d", s.code());
  }
  printf("%d failed\n", bad);
  return bad != 0;
}
