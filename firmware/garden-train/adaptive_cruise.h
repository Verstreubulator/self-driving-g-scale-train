// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Adaptive cruise control: an even speed around the track, without a voltage change while the locomotive is in a curve
// (my idea, 27 Dec 2026). Not used when the motor's numbers are set: then speed_hold.h holds the speed.
// Why: cruise.h changes the voltage at every card. The card in the middle of a curve is read by the battery car just when the
// locomotive leaves the curve, and all six slow derailments with cruise control on ended at that spot.
// How: every curve has its own voltage and so has the straight after it, in points of the speed setting on top of it:
//   straight -> curve   a little before the curve (LEAD), so the locomotive goes in with the voltage it needs there
//   in the curve        nothing changes
//   curve -> straight   only when the last driving wheels are out of the curve
// The points come from the train file (track_turns), measured with voltage and speed of about 720 laps, so the first lap is
// already right. The train then learns two things from the time between the cards: all_ = the state of the locomotive now
// (stiff after a rest, a longer train, a tired battery), and a small correction for each curve. What it learned is used at
// the next change, never in the middle of a curve.
// Where the train is between two cards is counted from its measured speed, and put right at every card.
// Without track_turns the train uses cruise.h. No hardware in here, so it can be tested on a PC.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace train {

class AdaptiveCruise {
 public:
  static constexpr int MAX_ZONES = 64;         // two for each curve
  static constexpr float STANDS_PCT = 13.6f;   // below this setting the motor doesn't turn the wheels
  static constexpr float UP = 13.0f, DOWN = 25.0f;  // most it may add / take away
  static constexpr float GAIN_ALL = 0.15f, GAIN_ZONE = 0.10f;
  static constexpr float BELIEVE = 0.15f;      // a bigger error counts as this much (15 %) ...
  static constexpr float IGNORE = 0.35f;       // ... and one this big teaches nothing: a missed or late card, a derailment
  static constexpr float SLEW = 12.0f, FADE = 15.0f;  // points per second: to a new voltage / back to nothing
  static constexpr float NEAR_FT = 0.15f;      // a card this close to a change is that change

  // turns = "21.9-5.7:2.4:-2.4,10.7-16.9:0:0" = curve from-to (feet, as in track_cards) : points in the curve : points on the
  // straight after it. nose_ft = from the front reader to the front of the locomotive, wheels_ft = from there to its last
  // driving wheels, lead_ft = how far before the curve the voltage changes. False = not usable (cruise.h is used).
  bool set_track(const std::string &turns, float lap_ft, float nose_ft, float wheels_ft, float lead_ft) {
    n_ = 0;
    lap_ = lap_ft;
    if (lap_ <= 0) return false;
    const char *p = turns.c_str();
    float a, b, in, out;
    int used;
    while (n_ + 2 <= MAX_ZONES && sscanf(p, " %f-%f:%f:%f %n", &a, &b, &in, &out, &used) == 4) {
      zone_[n_++] = Zone{wrap_(a - lead_ft - nose_ft), wrap_(a - nose_ft), in, true};
      zone_[n_++] = Zone{wrap_(b + wheels_ft - nose_ft), 0, out, false};
      p += used;
      if (*p != ',') break;
      p++;
    }
    if (*p != 0) n_ = 0;  // a typing error: better the old cruise control than half a track
    // A straight too short for the whole locomotive and the lead: a shorter lead, or none
    for (int i = 0; i < n_; i += 2) {
      Zone &s = zone_[i + 1], &c = zone_[(i + 2) % n_];
      if (n_ == 2) break;
      float to_s = dist_(zone_[i].from, s.from), to_c = dist_(zone_[i].from, c.from), room = dist_(zone_[i].from, c.inside);
      if (to_s < to_c) continue;
      if (to_s < room) c.from = s.from;
      else c.from = c.inside;
      s.from = wrap_(c.from - 0.05f);
    }
    forget();
    return n_ > 0;
  }
  bool ready() const { return n_ > 0; }
  void set_boost(float pct) { boost_ = std::max(0.0f, std::min(15.0f, pct)); }  // this much faster into and through the curves

  void forget() {
    all_ = 0;
    for (int i = 0; i < n_; i++) zone_[i].v = 0;
    lost();
  }
  void lost() {  // standing, reverse: where the train is no longer counts
    z_ = -1;
    card_ft_ = -1;
    fps_ = 0;
    seen_ = 0;
    want_ = all_;
  }
  void cut() { trim_ = std::min(trim_, 0.0f); }  // a safety stop: any extra voltage off at once

  // Every control tick. on = cruise control may work now; setting = the ramped speed setting; target = its speed in ft/s
  float tick(float dt, bool on, float setting, float target) {
    if (!on || fabsf(setting - last_) > 0.01f) steady_ = false;  // only stretches at one even setting teach it anything
    last_ = setting;
    if (card_ft_ >= 0) {
      float v = fps_ > 0 && fabsf(fps_ - target) < target * IGNORE ? fps_ : target;
      pos_ = wrap_(pos_ + v * dt);
      enter_(zone_at_(pos_), setting);
    }
    float want = on ? clamp_(want_) : 0.0f;
    float step = (on ? SLEW : FADE) * dt;
    trim_ += std::max(-step, std::min(step, want - trim_));
    float out = trim_ * std::max(0.0f, std::min(1.0f, (setting - 15.0f) / 20.0f));  // nothing while starting or stopping
    sum_ += out * dt;
    sum_s_ += dt;
    return out;
  }

  // A card at the leading reader. at = its place on the track (ft), ft = distance from the card before, next = no card missed
  // in between, seen_ms / now_ms = when it was read / when the report arrived
  void on_card(float at, float ft, bool next, uint32_t seen_ms, uint32_t now_ms, float target, float setting) {
    if (at == card_ft_) return;
    float s = (int32_t) (seen_ms - ms_) / 1000.0f;
    if (card_ft_ >= 0 && ft > 0 && s > 0.2f && target > 0) {
      fps_ = ft / s;
      int z = zone_at_(card_ft_);
      // The locomotive was in the curve, at the curve's own voltage, all the way between the two cards
      bool curve = next && zone_[z].turn && z_ == z && done_ && in_(card_ft_ + NEAR_FT, zone_[z].inside, zone_[(z + 1) % n_].from) &&
                   dist_(card_ft_, at) <= dist_(card_ft_, zone_[(z + 1) % n_].from) + NEAR_FT;
      float goal = target * (1.0f + boost_ / 100.0f);
      float e = 1.0f - fps_ / goal;  // + = too slow
      if (steady_ && curve && fabsf(e) < IGNORE) {
        e = std::max(-BELIEVE, std::min(BELIEVE, e));
        float err = (sum_s_ > 0 ? sum_ / sum_s_ : 0.0f) + e * (setting - STANDS_PCT) * (1.0f + boost_ / 100.0f) - plan_(z, setting);
        seen_++;
        all_ = clamp_(all_ + std::max(GAIN_ALL, 0.5f / seen_) * err);  // quickly at first: the locomotive is stiff after a rest
        zone_[z].v = std::max(-6.0f, std::min(6.0f, zone_[z].v + GAIN_ZONE * err));
        share_();
      }
    }
    card_ft_ = at;
    ms_ = seen_ms;
    float late = std::max(0.0f, std::min(2.0f, (int32_t) (now_ms - seen_ms) / 1000.0f));
    float v = fps_ > 0 && fabsf(fps_ - target) < target * IGNORE ? fps_ : target;
    pos_ = wrap_(at + v * late);
    enter_(zone_at_(pos_ + NEAR_FT), setting);
    steady_ = true;
    sum_ = sum_s_ = 0;
    done_ = true;
  }
  float trim() const { return trim_; }
  float all() const { return all_; }
  int zone() const { return z_; }  // -1 = not known yet; even = curve, odd = the straight after it
  float position() const { return card_ft_ >= 0 ? pos_ : -1; }

 protected:
  struct Zone { float from{0}, inside{0}, map{0}; bool turn{false}; float v{0}; };  // from = where the front reader is at the change
  static float clamp_(float v) { return std::max(-DOWN, std::min(UP, v)); }
  float wrap_(float x) const { x = fmodf(x, lap_); return x < 0 ? x + lap_ : x; }
  float dist_(float a, float b) const { return wrap_(b - a); }
  bool in_(float x, float a, float b) const { return dist_(a, x) <= dist_(a, b); }
  int zone_at_(float x) const {
    int best = 0;
    for (int i = 1; i < n_; i++) if (dist_(zone_[i].from, x) < dist_(zone_[best].from, x)) best = i;
    return best;
  }
  float plan_(int z, float setting) const {
    float extra = zone_[z].turn ? boost_ / 100.0f * std::max(0.0f, setting - STANDS_PCT) : 0.0f;
    return clamp_(all_ + zone_[z].map + zone_[z].v + extra);
  }
  void enter_(int z, float setting) {
    if (z == z_) return;
    if (z_ < 0) {  // just started, perhaps in the middle of a curve: no change until the next place for one
      z_ = z;
      return;
    }
    if ((z + 1) % n_ == z_ && dist_(pos_, zone_[z_].from) < 1.0f) return;  // counted a little too far: stay
    z_ = z;
    want_ = plan_(z, setting);
    done_ = false;
  }
  void share_() {  // what all curves have in common belongs to all_
    float sum = 0;
    int n = 0;
    for (int i = 0; i < n_; i++) if (zone_[i].turn) sum += zone_[i].v, n++;
    float m = sum / n;
    all_ = clamp_(all_ + m);
    for (int i = 0; i < n_; i++) if (zone_[i].turn) zone_[i].v -= m;
  }

  Zone zone_[MAX_ZONES];
  int n_{0}, z_{-1}, seen_{0};
  float lap_{0}, boost_{0}, all_{0}, want_{0}, trim_{0}, last_{0}, sum_{0}, sum_s_{0}, pos_{0}, card_ft_{-1}, fps_{0};
  uint32_t ms_{0};
  bool steady_{false}, done_{false};  // done_ = a card was read since the last voltage change
};

}  // namespace train
