// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Cruise control: the same real speed (feet per second) uphill, downhill, warm or cold.
// The speed setting stays what it is; this adds a correction to the motor voltage, in points of the setting:
//   all_     for the whole track: a warm motor, a longer train, a tired battery. Learned at every card
//   place_   for each stretch between two cards: a slope, a tight curve. Learned lap by lap, so the voltage changes
//            where the hill begins, not only after the train has slowed down
// It only sees the speed when a card is read, so cards every few feet (my plan for the garden) make it better.
// It keeps out of the way: no correction in reverse, while slowing for a stop, or at a safety stop. The derailment watch
// judges each stretch before the correction for it is made, and the correction has limits, so it can't hide a dragging train for long.
// No hardware in here, so it can be tested on a PC.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace train {

class Cruise {
 public:
  static constexpr int MAX_CARDS = 128;
  static constexpr float STANDS_PCT = 13.6f;   // below this setting the motor doesn't turn the wheels (demo_run.h)
  static constexpr float UP = 13.0f, DOWN = 25.0f;  // most it may add / take away
  static constexpr float GAIN_ALL = 0.15f, GAIN_PLACE = 0.25f;  // part of an error corrected at each card
  static constexpr float BELIEVE = 0.15f;      // a bigger error counts as this much (15 %) ...
  static constexpr float IGNORE = 0.35f;       // ... and one this big is not a slope: a missed or late card, a derailment
  static constexpr float SLEW = 12.0f;         // points per second: quick enough for cards every 2-3 ft
  static constexpr float FADE = 15.0f;         // points per second back to nothing when it is not wanted

  void forget() {  // everything learned
    all_ = 0;
    for (auto &p : place_) p = Place{};
    lost();
  }
  void lost() { i_ = -1; }  // standing, reverse: where the train is no longer counts

  // Every control tick. on = cruise control may work now; setting = the ramped speed setting. Returns the correction.
  float tick(float dt, bool on, float setting) {
    if (!on || fabsf(setting - last_) > 0.01f) steady_ = false;  // only stretches at one even setting teach it anything
    last_ = setting;
    float want = on ? want_() : 0.0f;
    float step = (on ? SLEW : FADE) * dt;
    trim_ += std::max(-step, std::min(step, want - trim_));
    float out = trim_ * std::max(0.0f, std::min(1.0f, (setting - 15.0f) / 20.0f));  // nothing while starting or stopping
    sum_ += out * dt;
    sum_s_ += dt;
    return out;
  }
  void cut() { trim_ = std::min(trim_, 0.0f); }  // a safety stop: any extra voltage off at once

  // A card at the leading reader. i = its place in the track's list, ft = real distance from the card before (as read),
  // next = no card missed in between, target = the wanted speed in ft/s, setting = the speed setting
  void on_card(int i, float ft, bool next, uint32_t seen_ms, float target, float setting) {
    if (i < 0 || i >= MAX_CARDS || i == i_) return;
    float s = (int32_t) (seen_ms - ms_) / 1000.0f;
    if (i_ >= 0 && steady_ && ft > 0 && s > 0.2f && target > 0) {
      float e = 1.0f - ft / s / target;  // + = too slow
      if (fabsf(e) < IGNORE) {
        e = std::max(-BELIEVE, std::min(BELIEVE, e));
        float d = e * (setting - STANDS_PCT);  // points needed: speed grows evenly with the points over STANDS_PCT
        // What this stretch really got (the correction needs a moment to change) plus what was missing, against the plan
        float err = (sum_s_ > 0 ? sum_ / sum_s_ : 0.0f) + d - want_();
        all_ = clamp_(all_ + GAIN_ALL * err);
        if (next) {
          Place &p = place_[i_];
          p.v = clamp_(p.v + GAIN_PLACE * err);
          p.known = true;
          share_();
        }
      }
    }
    i_ = i;
    ms_ = seen_ms;
    steady_ = true;
    sum_ = sum_s_ = 0;
  }
  float trim() const { return trim_; }

 protected:
  struct Place { float v{0}; bool known{false}; };
  static float clamp_(float v) { return std::max(-DOWN, std::min(UP, v)); }
  float want_() const { return clamp_(all_ + (i_ >= 0 ? place_[i_].v : 0.0f)); }
  // What all stretches have in common belongs to all_: then a stretch never driven before starts with the right voltage
  void share_() {
    float sum = 0;
    int n = 0;
    for (auto &p : place_) if (p.known) sum += p.v, n++;
    if (n < 3) return;
    float m = sum / n, moved = clamp_(all_ + m) - all_;
    all_ += moved;
    for (auto &p : place_) if (p.known) p.v -= moved;
  }

  Place place_[MAX_CARDS];
  float all_{0}, trim_{0}, last_{0}, sum_{0}, sum_s_{0};
  int i_{-1};
  uint32_t ms_{0};
  bool steady_{false};
};

}  // namespace train
