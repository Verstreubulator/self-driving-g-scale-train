// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Replays a day of real cards and motor settings (day-26dec.csv: ms,kind,value; F/R = front/rear reader, V = motor volts)
// through derail_watch.h
#include "derail_watch.h"
#include "demo_run.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <map>
#include <algorithm>
using namespace train;
struct Ev {
  double ms;
  char k;
  std::string v;
};
static std::string hms(double ms) {
  char b[16];
  int s = 11 * 3600 + 46 * 60 + 40 + (int)(ms / 1000);
  snprintf(b, 16, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
  return b;
}
static int run(const char *file, int seed, float inches, bool show) {
  std::vector<Ev> ev;
  std::vector<std::pair<double, double>> V;
  std::ifstream f(file);
  std::string l;
  while (std::getline(f, l)) {
    size_t i = l.find(','), j = l.find(',', i + 1);
    Ev e{atof(l.c_str()), l[i + 1], l.substr(j + 1)};
    if (e.k == 'V')
      V.push_back({e.ms, atof(e.v.c_str()) / 18 * 100});
    else if (e.k != 'D')
      ev.push_back(e);
  }
  LapTable T;
  T.set("50:17.9,65:13.7,75:11.1,100:8.3");
  DerailWatch w;
  w.set_track("5660035:0,5610768:2.8,5610773:8.0,5610733:13.6,5610738:19.2", 22.2f);

  if (seed) {
    srand(seed);
    double from = (rand() % 3600) * 1000.0;
    std::map<std::string, double> sh;
    float lim = inches / 12;  // from a random moment on every card lies up to +-inches off
    for (auto &e : ev)
      if ((e.k == 'F' || e.k == 'R') && e.ms > from) {
        if (!sh.count(e.v)) sh[e.v] = ((rand() % 2001) / 1000.0 - 1) * lim;
        double p = 0;
        for (auto &q : V)
          if (q.first <= e.ms) p = q.second;
        float ls = T.lap_any_s(p);
        if (ls > 0) e.ms += sh[e.v] / (22.2 / ls) * 1000;
      }
    std::sort(ev.begin(), ev.end(), [](const Ev &x, const Ev &y) { return x.ms < y.ms; });
  }
  size_t n = 0, vi = 0;
  double end = ev.back().ms;
  std::vector<double> where;
  int alarms = 0, cards = 0;
  bool muted = false;
  std::map<int, int> hist;
  for (double t = V[0].first; t < end; t += 10) {
    while (vi + 1 < V.size() && V[vi + 1].first <= t) vi++;
    double p = V[vi].second;
    bool steady = true;
    if (vi + 1 < V.size()) {
      double g = V[vi + 1].first - V[vi].first, d = V[vi + 1].second - V[vi].second;
      double from = V[vi + 1].first - 1000;
      if (fabs(d) > 1) {
        if (t > from) {
          p += d * (t - std::max(from, V[vi].first)) / std::max(1.0, std::min(1000.0, g));
          steady = false;
        }
      }
    }
    if (vi > 0 && t - V[vi].first < 1000 && fabs(V[vi].second - V[vi - 1].second) > 1) steady = false;
    if (p <= 1) {
      w.reset();
      muted = false;
      while (n < ev.size() && ev[n].ms <= t) n++;
      continue;
    }
    auto e = w.tick(0.01f, T.lap_any_s(p), steady);
    if (e && !muted) {
      where.push_back(t);
      if (show) printf("%s OVERDUE at %.0f %%\n", hms(t).c_str(), p);
      alarms++;
      muted = true;
    }
    while (n < ev.size() && ev[n].ms <= t) {
      auto &x = ev[n++];
      if (x.k == 'F' || x.k == 'R') {
        cards++;
        auto q = w.on_card(x.k == 'R', strtoul(x.v.c_str(), 0, 10), (uint32_t)x.ms);
        if (steady && !muted) {
          hist[(int)floor(w.ratio() * 20)]++;
        }
        if (q && !muted) {
          where.push_back(t);
          if (show) printf("%s SLOW %.2f at card %s %c, %.0f %%\n", hms(t).c_str(), w.ratio(), x.v.c_str(), x.k, p);
          alarms++;
          muted = true;
        }
      }
    }
  }
  int hit = 0;
  for (double x : where)
    if ((x > 1917000 && x < 1927000) || (x > 2324000 && x < 2345000))
      hit++;  // 12:18:37-47 and 12:25:24-45 = the two real ones
  if (!show) return hit * 100 + (alarms - hit);
  printf("%d cards, %d alarms; ratios:", cards, alarms);
  for (auto &h : hist) printf(" %.2f:%d", h.first / 20.0, h.second);
  puts("");
  return hit * 100 + (alarms - hit);
}
// Fails when the unchanged day doesn't give exactly the two real derailments, or when card positions up to 2 in off spoil it
int main(int c, char **a) {
  const char *file = c > 1 ? a[1] : "day-26dec.csv";
  int bad = run(file, 0, 0, true) != 200;
  for (float in : {1.0f, 2.0f, 3.0f, 4.0f, 6.0f}) {
    int both = 0, fa = 0, runs = 0;
    for (int k = 1; k <= 60; k++) {
      int r = run(file, k * 7 + 1, in, false);
      both += r / 100 == 2;
      fa += r % 100;
      runs++;
    }
    printf("cards up to %.0f in off: %d runs, both derailments found %d, false alarms %d\n", in, runs, both, fa);
    if (in <= 2) bad += both != runs || fa != 0;
  }
  printf("%d failed\n", bad);
  return bad;
}
