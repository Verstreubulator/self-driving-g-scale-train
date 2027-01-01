// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// PC test of demo_run.h + station_stop.h together, on a simulated 22 ft oval. g++ -std=c++17 -I<garden-train>
// test_demo.cpp
#include "station_stop.h"
#include "demo_run.h"
#include <vector>
using namespace train;
struct Card {
  uint32_t id;
  double pos;
};
static std::vector<Card> cards = {{5660035, 0}, {5610768, 2.7}, {5610773, 8.0}, {5610733, 13.4}, {5610738, 18.9}};
static LapTable T;
double base = 1;
double vel(double d) {
  if (d <= 2) return 0;
  double l = T.lap_s(std::min(70.0, std::max(45.0, d)));
  double v = 22 / l;
  return base * (d < 45 ? std::max(0.0, d * 0.0326 - 0.21) : v);
}
int bad = 0;
void check(bool ok, const char* n) {
  printf("%-46s %s\n", n, ok ? "ok" : "FAIL");
  if (!ok) bad++;
}
struct Res {
  int laps50 = 0, laps60 = 0, total = 0;
  int end = 0;
  double off = 0, t = 0, endT = 0;
};  // end: 1 station stop, 2 slow lap, 3 no card, 4 never
struct Opt {
  double p1 = 50;
  int n1 = 5;
  double p2 = 60;
  int n2 = 5;
  double start = 0.17;
  bool at = true;
  double accel = 12;
  double derailAt = -1;
  bool vanish = false;
  std::vector<int> miss;
  double finishAt = -1;
  double maxv = 100;
  double slowFrom = -1;
  double wait = 0;
};
Res sim(Opt o) {
  DemoRun d;
  StationStop s;
  d.set_laps_table("45:17.3,50:15.4,60:12.5,70:10.7");
  d.set_point_card(5660035);
  s.set_stop_card(5660035);
  s.set_slow_card(5610733);
  d.set_first(o.p1, o.n1);
  d.set_second(o.p2, o.n2);
  Res r;
  uint32_t off = 4294900000u;
  d.start(off, o.at);
  if (d.laps() == 1) s.arm();
  double pos = o.start, duty = 0;
  bool latched = false;
  int n = 0;
  for (uint32_t ms = 0; ms < 400000; ms += 20) {
    uint32_t now = off + ms;
    double t = ms / 1000.0;
    auto drive = [&] { return s.state() == StationStop::IDLE || s.state() == StationStop::ARMED; };
    double pct = std::min((double)d.speed(), o.maxv);
    if (o.finishAt > 0 && t >= o.finishAt) {
      s.arm();
      o.finishAt = -1;
    }
    if (duty <= 0 && !latched)
      d.restart_clock(now);
    else if (!latched && drive() && d.tick(now, pct) == DemoRun::NO_CARD) {
      latched = true;
      r.end = 3;
      r.endT = t;
      d.cancel();
      s.cancel();
    }
    double target = latched || t < o.wait ? 0 : s.limit(pct), dec = s.decel(duty) > 0 ? s.decel(duty) : 12;
    if (target > duty)
      duty = std::min(target, duty + o.accel * .02);
    else if (target < duty)
      duty = std::max(target, duty - dec * .02);
    base = (o.derailAt > 0 && t > o.derailAt) ? 0 : (o.slowFrom >= 0 && t > o.slowFrom ? 0.75 : 1.05);
    double np = pos + vel(duty) * .02;
    for (auto& c : cards)
      for (int l = 0; l < 40; l++) {
        double p = c.pos + l * 22;
        if (pos < p && np >= p) {
          n++;
          bool m = false;
          for (int k : o.miss) m |= k == n;
          if (m || latched) continue;
          if (c.id == 5660035) {
            r.total++;
            if (duty > 55)
              r.laps60++;
            else if (duty > 45)
              r.laps50++;
          }
          s.on_card(c.id, now + 70);
          if (d.active() && drive()) {
            auto e = d.on_card(c.id, now, pct, duty > pct - .5 && duty < pct + .5);
            if (e == DemoRun::LAST_LAP) s.arm();
            if (e == DemoRun::LAP_SLOW) {
              latched = true;
              r.end = 2;
              r.endT = t;
              d.cancel();
              s.cancel();
            }
          }
        }
      }
    pos = np;
    if (latched && duty <= 0) {
      r.t = t;
      return r;
    }
    if (s.tick(now, duty)) {
      r.end = 1;
      r.off = fmod(pos, 22);
      if (r.off > 11) r.off -= 22;
      r.off *= 12;
      r.t = t;
      return r;
    }
  }
  r.end = 4;
  return r;
}
bool at(Res r) {
  return r.end == 1 && r.off >= 0 && r.off < 3;
}
int main() {
  T.set("45:17.3,50:15.4,60:12.5,70:10.7");
  check(fabs(T.lap_s(50) - 15.4) < .01 && T.lap_s(55) > 12.5 && T.lap_s(55) < 15.4 && T.lap_s(40) == 0 &&
            T.lap_s(71) == 0,
        "lap table");
  LapTable e;
  e.set("");
  check(e.lap_s(50) == 0, "empty lap table");
  e.set("45:17.3,junk");
  check(e.lap_s(45) > 17 && e.lap_s(50) == 0, "bad lap table entry ignored");
  Res r = sim({});
  printf("   total %d laps, 50%%:%d 60%%:%d, %.1f s, %.1f in past\n", r.total, r.laps50, r.laps60, r.t, r.off);
  check(at(r) && r.total == 10, "5 at 50, 5 at 60, stops at the card");
  Opt o;
  o.n1 = 0;
  o.n2 = 1;
  check((r = sim(o), at(r) && r.total == 1), "1 lap only");
  o = {};
  o.n1 = 2;
  o.n2 = 0;
  check((r = sim(o), at(r) && r.total == 2), "second part 0 laps");
  o = {};
  o.p1 = 60;
  o.p2 = 45;
  o.n1 = 2;
  o.n2 = 2;
  check((r = sim(o), at(r) && r.total == 4), "fast then slow");
  o = {};
  o.accel = 5;
  check((r = sim(o), at(r) && r.total == 10), "slow acceleration");
  o = {};
  o.accel = 2;
  check((r = sim(o), r.end == 1 || r.end == 3), "very slow acceleration (2 %/s)");
  printf("   -> end %d\n", r.end);
  o = {};
  o.wait = 8;
  check((r = sim(o), at(r) && r.total == 10), "8 s wait before the motor starts");
  o = {};
  o.start = 5;
  o.at = false;
  check((r = sim(o), at(r) && r.total == 10), "starts 5 ft past the point");
  o = {};
  o.start = 17;
  o.at = false;
  check((r = sim(o), at(r) && r.total == 11), "starts 5 ft before the point");
  o = {};
  o.derailAt = 40;
  check((r = sim(o), r.end == 3 && r.endT < 48), "stands still at 40 s (loco derailed)");
  printf("   stop after %.1f s\n", r.endT - 40);
  o = {};
  o.slowFrom = 30;
  check((r = sim(o), r.end == 2 || r.end == 3), "runs 25 % slower from 30 s");
  printf("   end %d after %.1f s\n", r.end, r.endT - 30);
  o = {};
  o.slowFrom = 0;
  r = sim(o);
  check(r.end == 2 || r.end == 3 || r.end == 1, "slow from the first lap");
  printf("   end %d at %.1f s\n", r.end, r.endT);
  for (int k = 1; k < 50; k++) {
    o = {};
    o.miss = {k};
    r = sim(o);
    if (!at(r) || r.total < 9 || r.total > 12) {
      printf("   card %d missed: end %d laps %d\n", k, r.end, r.total);
      bad++;
    }
  }
  check(true, "any one card missed: carries on");
  o = {};
  o.miss = {50};
  r = sim(o);
  check(r.end == 1 && r.off < 130, "last start card missed: stops a little further on");
  printf("   %.0f in past\n", r.off);
  o = {};
  o.miss = {7, 8};
  check((r = sim(o), r.end == 3), "two cards in a row missed: stops");
  o = {};
  o.finishAt = 33;
  check((r = sim(o), at(r) && r.total <= 4), "stop at charging point pressed on lap 3");
  printf("   stopped after %d laps\n", r.total);
  o = {};
  o.maxv = 50;
  check((r = sim(o), at(r) && r.total == 10), "max throttle 50 limits the demo");
  o = {};
  o.p1 = 30;
  o.p2 = 100;
  o.n1 = 1;
  o.n2 = 2;
  check((r = sim(o), at(r)), "speeds outside the table");
  DemoRun d;
  check(!d.start(1, true), "no charging card: refused");
  d.set_point_card(5);
  d.set_first(50, 0);
  d.set_second(50, 0);
  check(!d.start(1, true), "no laps: refused");
  printf(bad ? "%d FAILED\n" : "ALL PASSED\n", bad);
  return bad;
}
