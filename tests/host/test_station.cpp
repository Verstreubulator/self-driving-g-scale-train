// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#include "station_stop.h"
#include <cstdio>
#include <vector>
#include <cmath>
#include <algorithm>
using namespace train;
using S = StationStop;
// oval: card positions in ft from the start card, 22 ft lap; speed ft/s from the measured lap times
struct Card {
  uint32_t id;
  double pos;
};
static std::vector<Card> cards = {{5660035, 0}, {5610768, 2.7}, {5610773, 8.0}, {5610733, 13.4}, {5610738, 18.9}};
double speed(double d) {
  return d <= 2 ? 0 : std::max(0.0, d * 0.0265 - 0.34);
}  // % of 15.84 V, from the laps of 26 Dec 2026: 52%:1.22 76%:2.0 crawl 32%:.63
int bad = 0;
void sim(const char* name, double thr, std::vector<int> missSlow, std::vector<int> missStop, int wantRes, double lo,
         double hi, double armAt = 5, double crawl = 36, bool stuck = false, uint32_t early = 0, double maxrate = 99) {
  S st;
  st.set_stop_card(5660035);
  st.set_slow_card(5610733);
  st.set_early_card(early);
  double rate = 0;
  st.set_crawl(crawl);
  double pos = 0.2, duty = 0;
  bool run = true;
  int nslow = 0, nstop = 0;
  double t = 0;
  bool armed = false;
  double maxd = 0;
  for (uint32_t ms = 0; ms < 200000; ms += 20) {
    t = ms / 1000.0;
    if (!armed && t >= armAt) {
      if (!st.arm()) {
        printf("%s arm refused\n", name);
        bad++;
        return;
      }
      armed = true;
    }
    double target = st.limit(run ? thr : 0), dec = st.decel(duty) > 0 ? st.decel(duty) : 10;
    if (target < duty && duty > crawl + 5) rate = std::max(rate, dec);
    if (target > duty)
      duty = std::min(target, duty + 10 * 0.02);
    else if (target < duty)
      duty = std::max(target, duty - dec * 0.02);
    maxd = std::max(maxd, duty);
    double v = speed(duty);
    if (stuck && st.state() == S::SLOWING && duty <= crawl) v = 0;
    double np = pos + v * 0.02;
    for (auto& c : cards)
      for (int lap = 0; lap < 12; lap++) {
        double p = c.pos + lap * 22;
        if (pos < p && np >= p) {
          bool miss = false;
          if (c.id == 5610733) {
            nslow++;
            for (int k : missSlow) miss |= k == nslow;
          }
          if (c.id == 5660035) {
            nstop++;
            for (int k : missStop) miss |= k == nstop;
          }
          if (!miss) st.on_card(c.id, ms + 70);
        }
      }
    pos = np;
    if (st.tick(ms, duty)) {
      run = false;
      double off = fmod(pos, 22);
      if (off > 11) off -= 22;
      bool ok = st.result() == wantRes && off * 12 >= lo && off * 12 <= hi && !st.active() && rate <= maxrate;
      printf("%-34s t %5.1f s result %d  %6.1f in from the card, slows at %.1f %%/s  %s\n", name, t, st.result(),
             off * 12, rate, ok ? "ok" : "FAIL");
      if (!ok) bad++;
      return;
    }
  }
  printf("%-34s never stopped  %s\n", name, wantRes < 0 ? "ok" : "FAIL");
  if (wantRes >= 0) bad++;
}
int main() {
  for (double v : {36, 45, 60, 70, 77}) {
    char b[40];
    snprintf(b, 40, "throttle %.0f", v);
    sim(b, v, {}, {}, S::AT_POINT, 0, 3);
  }
  sim("armed 1 s after leaving", 60, {}, {}, S::AT_POINT, 0, 3, 1);
  sim("armed just after the slow card", 60, {}, {}, S::AT_POINT, 0, 3, 11.0);
  sim("slow card missed once", 70, {1}, {}, S::AT_POINT, 0, 3);
  sim("slow card always missed", 70, {1, 2, 3, 4, 5}, {}, S::LATE, 5, 90);
  sim("charging card missed", 70, {}, {1}, S::LOST, -60, 120);
  sim("both missed first lap", 60, {1}, {1}, S::AT_POINT, 0, 3);
  sim("train stuck in the crawl", 60, {}, {}, S::LOST, -200, 200, 5, 36, true);
  sim("crawl 25", 60, {}, {}, S::AT_POINT, 0, 3, 5, 25);
  for (double v : {60, 70, 75, 80, 85, 90, 95, 100}) {
    char b[40];
    snprintf(b, 40, "early card, throttle %.0f", v);
    sim(b, v, {}, {}, S::AT_POINT, 0, 3, 5, 36, false, 5610773, 10.1);
  }
  sim("early card missed, throttle 90", 90, {}, {}, S::AT_POINT, 0, 3, 5, 36, false, 999);
  {  // two places: the other button changes the destination, braking on the card can't be changed, cancel leaves
     // nothing behind
    S t;
    t.set_stop_card(1);
    t.set_slow_card(2);
    t.set_early_card(3);
    t.set_stop_card(4, S::MAINTENANCE);
    t.set_slow_card(5, S::MAINTENANCE);
    t.set_early_card(6, S::MAINTENANCE);
    t.set_crawl(32);
    auto ck = [&](bool ok, const char* w) {
      if (!ok) {
        printf("FAIL two places: %s\n", w);
        bad++;
      }
    };
    ck(t.arm(S::MAINTENANCE) && t.active(S::MAINTENANCE) && !t.active(S::CHARGING), "armed");
    t.on_card(2, 100);
    t.on_card(3, 150);
    ck(t.state() == S::ARMED && t.limit(90) == 90, "other place's cards ignored");
    t.on_card(6, 200);
    ck(t.limit(90) == 70, "own early card");
    ck(t.arm(S::CHARGING) && t.active(S::CHARGING) && !t.active(S::MAINTENANCE) && t.limit(90) == 90, "changed");
    t.on_card(2, 300);
    ck(t.state() == S::SLOWING, "slow");
    t.on_card(4, 400);
    ck(t.state() == S::SLOWING, "other stop card ignored");
    ck(t.arm(S::MAINTENANCE) && t.state() == S::ARMED && t.limit(60) == 60, "changed while slowing");
    t.on_card(5, 500);
    t.on_card(4, 600);
    ck(t.state() == S::BRAKING, "brake");
    t.arm(S::CHARGING);
    ck(t.place() == S::MAINTENANCE && t.state() == S::BRAKING, "no change while braking");
    ck(t.tick(700, 0) && t.result() == S::AT_POINT && t.place() == S::MAINTENANCE && !t.active(), "done");
    S u;
    u.set_stop_card(1);
    u.set_slow_card(2);
    ck(!u.arm(S::MAINTENANCE) && u.arm(), "unset place refused");
  }
  S a;
  a.set_stop_card(5660035);
  if (a.arm()) {
    puts("FAIL arm without slow card");
    bad++;
  }
  a.set_slow_card(5660035);
  if (a.arm()) {
    puts("FAIL same card");
    bad++;
  }
  a.set_slow_card(5);
  a.arm();
  a.on_card(5, 100);
  a.cancel();
  if (a.active() || a.limit(60) != 60 || a.decel(60) != 0 || a.tick(1, 0)) {
    puts("FAIL cancel");
    bad++;
  }
  a.arm();
  a.on_card(5, 4294967000u);
  if (a.tick(500, 30) || a.state() != S::SLOWING) {
    puts("FAIL clock wrap");
    bad++;
  }
  printf(bad ? "%d FAILED\n" : "ALL PASSED\n", bad);
  return bad;
}
