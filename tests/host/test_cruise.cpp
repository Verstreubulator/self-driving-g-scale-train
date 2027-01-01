// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Cruise control on a simulated track: does the real speed stay even, with hills, a motor that warms up, cards a little
// off and read a little late?
#include "cruise.h"
#include "derail_watch.h"
#include "demo_run.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
using namespace train;
static int bad = 0;
static void ck(bool ok, const char* w) {
  printf("  %-78s %s\n", w, ok ? "ok" : "FAIL");
  if (!ok) bad++;
}
static double rnd() {
  return (rand() % 20001) / 10000.0 - 1;
}
struct Sim {
  std::vector<double> at;
  double lap;
  std::vector<double> load;
  double warm = 0, set = 100, off_in = 0.7, late = 0.03, miss = 0.02;
  bool on = true;
  double derail_at = 1e9;
  // result per lap: slowest / fastest stretch, mean (true speed, ft/s), biggest correction; derailment alarms
  struct R {
    double lo, hi, mean, trim, jump;
    int alarms;
    double alarm_t;
  };
  std::vector<R> run(int laps, int seed) {
    srand(seed);
    LapTable T;
    T.set("56.8:17.9,68.2:14.7,73.9:13.7,85.2:11.1,95.5:9.9,100:9.3");
    double scale = lap / 22.4;
    std::string s, t;
    char b[40];
    for (size_t i = 0; i < at.size(); i++) {
      snprintf(b, 40, "%s%d:%.2f", i ? "," : "", (int)i + 1, at[i]);
      s += b;
    }
    snprintf(b, 40, "%.2f", lap);
    DerailWatch w;
    w.set_track(s, lap);
    Cruise c;
    std::vector<double> shift;
    for (size_t i = 0; i < at.size(); i++) shift.push_back(rnd() * off_in / 12);
    std::vector<R> out;
    double pos = 0.3, duty = 0, time = 0;
    int last = -1;
    double k100 = 22.4 / 9.3 / (100 - 13.6);
    int cnt = 0;
    double trim = 0, prev = 0;
    int alarms = 0;
    double alarm_t = 0;
    for (int L = 0; L < laps; L++) {
      R r{99, 0, 0, 0, 0, 0, 0};
      double t0 = time;
      std::vector<double> sum(at.size()), tm(at.size());
      while (pos < lap * (L + 1)) {
        const double dt = 0.01;
        duty = std::min(set, duty + 10 * dt);
        prev = trim;
        trim = c.tick(dt, on, duty);
        r.jump = std::max(r.jump, fabs(trim - prev) / dt);
        double p = fmod(pos, lap);
        size_t seg = at.size() - 1;
        for (size_t i = 0; i < at.size(); i++)
          if (at[i] <= p) seg = i;
        double drive = std::min(113.6, duty + trim), drag = 0; /* the slope under the whole 9 ft train */
        for (int f = 0; f < 9; f++) {
          double x = fmod(pos + 5 - f + lap, lap);
          size_t g = at.size() - 1;
          for (size_t i = 0; i < at.size(); i++)
            if (at[i] <= x) g = i;
          drag += load[g] / 9;
        }
        drag += (time > derail_at ? 22 : 0);
        double v = std::max(0.0, k100 * (drive - 13.6 - drag) * (1 + warm * std::min(1.0, time / 600)));
        float ls = T.lap_any_s(duty) * scale;
        bool steady = duty >= set;
        float ld = T.lap_any_s(drive) * scale;
        if (w.tick(dt, ld, steady) && !alarms) {
          alarms++;
          alarm_t = time;
        }
        double np = pos + v * dt;
        for (size_t i = 0; i < at.size(); i++)
          for (int m = 0; m < 2; m++) {
            double q = at[i] + shift[i] + lap * (floor(pos / lap) + m);
            if (pos < q && np >= q) {
              if (rnd() * 0.5 + 0.5 < miss) continue;
              uint32_t ms = (uint32_t)((time + 5 + late * rnd()) * 1000);
              float target = w.lap_ft() / ls;
              int was = last;
              last = (int)i;
              c.on_card((int)i, was >= 0 ? w.distance(was, (int)i) : 0, was >= 0 && (int)i == (was + 1) % w.count(), ms,
                        target, duty);
              if (w.on_card(0, (uint32_t)i + 1, ms) && !alarms) {
                alarms++;
                alarm_t = time;
              }
              w.on_card(1, (uint32_t)i + 1, ms + (int)(late * 1000 * rnd()));
              cnt++;
            }
          }
        sum[seg] += v * dt;
        tm[seg] += dt;
        r.trim = std::max(r.trim, fabs(trim));
        pos = np;
        time += dt;
        if (time > 4000) return out;
      }
      for (size_t i = 0; i < at.size(); i++)
        if (tm[i] > 0) {
          r.lo = std::min(r.lo, sum[i] / tm[i]);
          r.hi = std::max(r.hi, sum[i] / tm[i]);
        }
      r.mean = lap / (time - t0);
      r.alarms = alarms;
      r.alarm_t = alarm_t;
      out.push_back(r);
    }
    return out;
  }
};
static void show(const char* n, const std::vector<Sim::R>& r) {
  printf("%s\n", n);
  for (size_t i : {(size_t)1, (size_t)2, (size_t)4, r.size() - 1})
    if (i < r.size())
      printf("    lap %2zu: %.2f .. %.2f ft/s, mean %.2f, correction up to %.1f points, alarms %d\n", i + 1, r[i].lo,
             r[i].hi, r[i].mean, r[i].trim, r[i].alarms);
}
int main() {
  const double T = 22.4 / 9.3;  // 2.41 ft/s
  Sim oval{{0, 2.6, 8.2, 11.2, 13.8, 19.4}, 22.4, {0, 0, 0, 0, 0, 0}};
  auto worst = [&](Sim s, int laps, int from, double& lo, double& hi, double& jump, int& al) {
    lo = 99;
    hi = 0;
    jump = 0;
    al = 0;
    for (int k = 1; k <= 40; k++) {
      auto r = s.run(laps, k);
      if ((int)r.size() < laps) {
        lo = 0;
        return;
      }
      for (int i = from; i < laps; i++) {
        lo = std::min(lo, r[i].lo);
        hi = std::max(hi, r[i].hi);
        jump = std::max(jump, r[i].jump);
      }
      al += r.back().alarms;
    }
  };
  double lo, hi, j;
  int al;
  char b[120];
  {
    Sim s = oval;
    s.warm = .03;
    show("Flat oval, motor gets 3 % faster as it warms, cruise control on", s.run(40, 1));
    auto off = s;
    off.on = false;
    show("  the same, off", off.run(40, 1));
    worst(s, 60, 6, lo, hi, j, al);
    snprintf(b, 120, "flat, 40 runs: %.2f..%.2f ft/s from lap 7 on (within 5 %%)", lo, hi);
    ck(lo > T * .95 && hi < T * 1.05, b);
    ck(al == 0, "no false derailment alarm");
    ck(j < 16, "correction never jumps");
  }
  {
    Sim g{{}, 60, {}};
    for (int i = 0; i < 24; i++) {
      g.at.push_back(i * 2.5);
      g.load.push_back(i >= 6 && i < 12 ? 12 : i >= 15 && i < 21 ? -14 : 0);
    }  // cards every 2.5 ft, a hill up and a hill down
    show("Garden loop, 60 ft, cards every 2.5 ft, uphill and downhill, on", g.run(20, 1));
    auto off = g;
    off.on = false;
    show("  the same, off", off.run(20, 1));
    for (double set : {60.0, 80.0, 95.0}) {
      Sim s = g;
      s.set = set;
      double t = set == 60 ? 1.33 : set == 80 ? 1.85 : 2.25;
      worst(s, 20, 8, lo, hi, j, al);
      snprintf(b, 120, "hills at %.0f %%, 40 runs: %.2f..%.2f ft/s from lap 9 on, alarms %d", set, lo, hi, al);
      auto o = s;
      o.on = false;
      double l2, h2;
      int a2;
      worst(o, 20, 8, l2, h2, j, a2);
      printf("      without cruise control %.2f..%.2f, alarms %d\n", l2, h2, a2);
      ck((hi - lo) < 0.7 * (h2 - l2) && al == 0, b);
      auto spread = [&](Sim q) {
        std::vector<double> v;
        for (int k = 1; k <= 40; k++) {
          auto r = q.run(20, k);
          for (size_t i = 8; i < r.size(); i++) v.push_back(r[i].hi - r[i].lo);
        }
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
      };
      double son = spread(s), soff = spread(o);
      auto z = s;
      z.miss = 0;
      snprintf(b, 120, "  usual fastest minus slowest in a lap: %.2f (no missed cards %.2f), without cruise %.2f ft/s",
               son, spread(z), soff);
      ck(son < 0.45 * soff, b);
      (void)t;
    }
  }
  {
    int found = 0;
    double sum = 0, mx = 0;
    Sim s = oval;
    s.derail_at = 150;
    for (int k = 1; k <= 60; k++) {
      s.late = .03;
      auto r = s.run(40, k);
      if (r.empty()) continue;
      double at = 0;
      for (auto& x : r)
        if (x.alarms) {
          at = x.alarm_t;
          break;
        }
      if (at >= 150) {
        found++;
        sum += at - 150;
        mx = std::max(mx, at - 150);
      }
    }
    {
      auto o = s;
      o.on = false;
      int f = 0;
      double m = 0;
      for (int k = 1; k <= 60; k++) {
        auto r = o.run(40, k);
        for (auto& x : r)
          if (x.alarms) {
            if (x.alarm_t >= 150) {
              f++;
              m = std::max(m, x.alarm_t - 150);
            }
            break;
          }
      }
      printf("      without cruise control: found %d of 60, %.1f s at most\n", f, m);
    }
    snprintf(b, 120,
             "derailment (drags 25 %%) with cruise control on: found %d of 60, after %.1f s on average, %.1f s at most",
             found, sum / std::max(1, found), mx);
    ck(found == 60 && mx < 12, b);
  }
  {
    Cruise c;
    for (int i = 0; i < 200; i++) c.tick(.01f, true, 100);
    c.on_card(0, 0, false, 1000, 2.4f, 100);
    uint32_t t = 1000;
    for (int k = 1; k < 60; k++) {
      t += 1300;
      for (int i = 0; i < 130; i++) c.tick(.01f, true, 100);
      c.on_card(k % 4, 2.6f, true, t, 2.4f, 100);
    }
    ck(c.tick(.01f, true, 100) > 10 && c.trim() <= 13.01f, "always too slow: correction stops at its limit");
    ck(c.tick(.01f, true, 14) == 0, "no correction at the start and end of a run");
    c.cut();
    ck(c.tick(.0f, true, 100) <= 0, "safety stop: extra voltage gone at once");
    for (int i = 0; i < 200; i++) c.tick(.01f, false, 100);
    ck(fabsf(c.trim()) < .01f, "switched off / slowing for a place: back to nothing");
    c.forget();
    c.on_card(1, 2.6f, true, 5000, 2.4f, 100);
    c.tick(.01f, true, 100);
    c.on_card(2, 2.6f, true, 9000, 2.4f, 100);
    c.tick(1, true, 100);
    ck(c.trim() == 0, "a huge error (missed card, derailment) teaches it nothing");
  }
  puts(bad ? "FAILED" : "ALL PASSED");
  return bad;
}
