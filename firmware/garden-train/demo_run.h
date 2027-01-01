// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// "Demo": a number of laps at one speed, more laps at a second speed, then "Stop at the charging point" (station_stop.h).
// It runs in the train itself (no Home Assistant or PC needed) and keeps its own speeds: the Throttle setting is not touched.
// No hardware in here, so it can be tested on a PC.
//   Laps are counted at the charging-point card. The last lap starts the stop at the charging point.
//   Derailment watch: LAP_SLOW = a lap took over 17 % longer than normal; NO_CARD = no card for much longer than normal.
//   NO_POINT = the charging-point card was not read for 3 laps.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace train {

// Normal lap times by speed, "45:17.3,50:15.4,60:12.5,70:10.7" (% : seconds), from the train's yaml. Between two entries
// the train's speed is interpolated; outside the table there is no lap check (lap_s = 0).
class LapTable {
 public:
  // k = this track's lap / the lap these times were measured on: a longer track takes longer at the same speed
  // false = an entry that can't be read or is out of order, or more than 8: what came before it is used
  bool set(const std::string &s, float k = 1) {
    n_ = 0;
    const char *p = s.c_str();
    float pct, sec;
    int used;
    bool ok = true;
    while (n_ < 8 && sscanf(p, " %f : %f %n", &pct, &sec, &used) == 2) {
      if (sec > 0 && (n_ == 0 || pct > pct_[n_ - 1])) {
        pct_[n_] = pct;
        sec_[n_++] = sec * k;
      } else {
        ok = false;
      }
      p += used;
      if (*p != ',') break;
      p++;
    }
    return ok && *p == 0;
  }
  float lap_s(float pct) const {
    if (n_ == 0 || pct < pct_[0] || pct > pct_[n_ - 1]) return 0;
    for (int i = 1; i < n_; i++)
      if (pct <= pct_[i]) {
        float k = (pct - pct_[i - 1]) / (pct_[i] - pct_[i - 1]);
        return 1.0f / ((1 - k) / sec_[i - 1] + k / sec_[i]);
      }
    return sec_[0];
  }

  // The same for every setting (derail_watch.h): below the table down to STANDS_PCT, above it like the last entry
  static constexpr float STANDS_PCT = 13.6f;  // about where the motor stops turning the wheels
  bool empty() const { return n_ == 0; }
  float lap_any_s(float pct) const {
    if (n_ == 0 || pct <= STANDS_PCT) return 0;
    if (pct < pct_[0]) return sec_[0] * (pct_[0] - STANDS_PCT) / (pct - STANDS_PCT);
    int top = n_ - 1;  // above the table (cruise control uphill): speed keeps growing evenly
    return pct > pct_[top] ? sec_[top] * (pct_[top] - STANDS_PCT) / (pct - STANDS_PCT) : lap_s(pct);
  }

 protected:
  float pct_[8]{}, sec_[8]{};
  int n_{0};
};

class DemoRun {
 public:
  enum Event : uint8_t { NOTHING, LAST_LAP, LAP_SLOW, NO_CARD, NO_POINT };
  static constexpr float SLOW_FACTOR = 1.17f;

  bool set_laps_table(const std::string &s, float k = 1) { return table_.set(s, k); }
  void set_point_card(uint32_t c) { point_ = c; }
  void set_first(float pct, int laps) { pct1_ = pct; laps1_ = laps; }
  void set_second(float pct, int laps) { pct2_ = pct; laps2_ = laps; }
  int laps() const { return laps1_ + laps2_; }
  float lap_any_s(float pct) const { return table_.lap_any_s(pct); }
  bool has_table() const { return !table_.empty(); }

  // at_point = the train stands on the charging-point card. False when it runs or the place is not known (after power on)
  bool start(uint32_t now, bool at_point) {
    if (point_ == 0 || laps() < 1) return false;
    active_ = true;
    at_point_ = at_point;
    done_ = 0;
    start_ms_ = last_card_ms_ = now;
    cards_ = 0;
    forget_();
    for (auto &s : since_) s = Seen{};
    return true;
  }
  void cancel() { active_ = false; }
  bool active() const { return active_; }
  float speed() const { return done_ < laps1_ || laps2_ < 1 ? pct1_ : pct2_; }
  // The last lap has begun (or the number of laps was lowered while it runs): time to ask for the stop at the charging point.
  // Asked at every card, not only once: a slow lap or a missed card must never make the demo run for ever.
  bool last_lap() const { return active_ && done_ >= laps() - 1; }
  int lap() const { return std::min(done_ + 1, laps()); }

  // A card seen by the leading reader. steady = the motor is at its full set speed `pct` (not speeding up or slowing down)
  Event on_card(uint32_t card, uint32_t seen, float pct, bool steady) {
    if (!active_) return NOTHING;
    last_card_ms_ = seen;
    cards_++;
    float before = speed();
    Event ev = NOTHING;
    if (steady) {
      Seen *s = slot_(card);
      if (s != nullptr) {
        float normal = table_.lap_s(pct);
        float lap = (seen - s->ms) / 1000.0f;  // 1.7 laps or more = this card was missed last time round, not a slow lap
        if (s->card == card && normal > 0 && lap > normal * SLOW_FACTOR && lap < normal * 1.7f) ev = LAP_SLOW;
        s->card = card;
        s->ms = seen;
      }
    } else {
      forget_();
    }
    if (card == point_ && (int32_t) (seen - start_ms_) > 4000) {  // not the card it started on
      // Started somewhere else on the track: the first piece counts as a lap only when it was most of one
      float normal = table_.lap_s(pct);
      bool part = done_ == 0 && !started_ && !at_point_ && seen - start_ms_ < (uint32_t) ((normal > 0 ? normal : 12.0f) * 750);
      started_ = true;
      if (!part) done_++;
      if (ev == NOTHING && done_ == laps() - 1) ev = LAST_LAP;
    }
    // Laps are counted at the charging-point card only. When that card can't be read (moved, broken, wrong number), some other
    // card comes by for the 4th time since = 3 laps without it: stop, or the demo would run for ever.
    // (The same card again within 3 s = the train stands or starts at the edge of it, not a new lap.)
    bool again = card == again_card_ && seen - again_ms_ < 3000u;
    again_card_ = card;
    again_ms_ = seen;
    for (auto &s : since_) {
      if (again) break;
      if (card == point_) s = Seen{};
      else if (s.card == card || s.card == 0) {
        s.card = card;
        if (++s.ms >= 4) ev = NO_POINT;  // ms = how many times
        break;
      }
    }
    if (speed() != before) forget_();
    return ev;
  }
  // Every control tick while the train is driving at full speed or speeding up (not while it slows for the charging point)
  Event tick(uint32_t now, float pct) const {
    if (!active_) return NOTHING;
    float normal = table_.lap_s(pct);
    if (normal <= 0) return NOTHING;  // the brain's own "front reader is silent" rule still watches
    float limit = normal * (cards_ < 2 ? 0.70f : 0.50f);  // cards at most a quarter lap apart: one missed is fine, two are not
    return (int32_t) (now - last_card_ms_) > (int32_t) (limit * 1000) ? NO_CARD : NOTHING;
  }
  void restart_clock(uint32_t now) {  // still standing (waiting for the first battery readings)
    start_ms_ = last_card_ms_ = now;
    started_ = false;
  }

 protected:
  struct Seen { uint32_t card{0}, ms{0}; };
  Seen *slot_(uint32_t card) {
    for (auto &s : seen_)
      if (s.card == card || s.card == 0) return &s;
    return nullptr;
  }
  void forget_() { for (auto &s : seen_) s = Seen{}; }

  LapTable table_;
  uint32_t point_{0}, start_ms_{0}, last_card_ms_{0}, again_card_{0}, again_ms_{0};
  float pct1_{50}, pct2_{60};
  int laps1_{5}, laps2_{5}, done_{0}, cards_{0};
  bool active_{false}, at_point_{false}, started_{false};
  Seen seen_[16], since_[16];
};

}  // namespace train
