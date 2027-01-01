// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Cruise control by speed: hold so many feet per second all the way around, with whatever voltage that takes.
// cruise.h and adaptive_cruise.h only see the speed when a card is read. Here the motor is its own speedometer: a turning motor
// pushes back with a voltage that grows with its speed, so
//   speed = (volts at the motor - ohm x amps) / volts per ft/s
// eight times a second, from the readings of INA260 #2. ohm and volts per ft/s are measured per locomotive (motor_ohm, motor_v_per_fps).
// A warm motor or slipping wheels make that a little wrong, so the cards put it right: the distance the motor says it went is compared
// with the real distance between cards, over a longer stretch (one card may lie an inch or two off).
// Two things can be off, and the difference is shared between them by how much each can be: the ohms (they were seen to
// move between 2.8 and 3.5 within two hours; at 0.23 ft/s most of the volts are lost in them, at 2.5 ft/s hardly any) and the volts per
// ft/s (2-3 % less when the motor is hot). Until then one factor stood for both, and what it had learned at one speed was wrong at the next.
// Two things the motor can't tell by itself (30 Dec 2026, from 5,000 laps of three days). Each is 0 = off until measured for a locomotive:
//   warmth: a motor that has rested is 3-5 % slower than its volts say, and that goes away in 15 to 30 minutes of driving (warm magnets
//           are weaker, so it turns faster). The heat is counted from the amps, and it goes on cooling down while the train stands.
//   turns:  in a tight turn the train is slower than its wheels say, more so the faster it goes. track_turns says where the turns are.
// A train that is off the rails and drags would not get slower any more, it would only get more volts: the derailment watch, which
// looks for a slow train, would see less. So every stretch between two cards also learns how many amps the motor needs there (the pull,
// nearly the same at every speed). Clearly more than usual on two stretches in a row, or very much more on one = it drags.
// No hardware in here, so it can be tested on a PC (test_speed_hold.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace train {

class SpeedHold {
 public:
  static constexpr float UP_V = 2.0f, DOWN_V = 4.0f;  // most it may add / take away
  // Part of the missing voltage put right at each motor reading (0.125 s): GAIN_0 + GAIN_FPS x wanted ft/s, at most GAIN_MAX. Until 29 Dec 2026
  // it was 0.6 every 0.25 s, a little late to hills and turns: up to 3.5 % fast at 2.4 ft/s. More than this gains nothing (simulator), and at
  // slow speeds the volts get restless, because the readings are never quite even: 1.2 could stop the train at 0.23 ft/s.
  static constexpr float GAIN_0 = 0.4f, GAIN_FPS = 0.3f, GAIN_MAX = 0.9f;
  static constexpr float SLEW_V = 4.0f;        // volts per second, so a correction is never a jerk
  static constexpr float IDLE_W = 0.43f;       // the motor driver's own use, part of the reading
  static constexpr float FIRST_FT = 6.0f, LONG_FT = 20.0f;  // compared with the cards: at least / at most over this way,
  static constexpr float LONG_S = 10.0f;       // in between: the way driven in this many seconds. Slow speeds need the cards more often
  static constexpr float OFF_K = 0.03f, OFF_OHM = 0.12f;  // how far volts per ft/s and ohms can be off, for sharing the difference
  static constexpr float CARD_GAIN = 0.5f;     // part of the difference put right each time
  static constexpr float IGNORE = 0.25f;       // a bigger difference teaches nothing: a missed card, wheels slipping, a derailment
  static constexpr int MAX_CARDS = 128, LEARNED = 2;  // passes before a stretch knows its normal amps
  static constexpr float DRAG_A = 0.28f, DRAG_ONE_A = 0.5f;  // this much over normal: on two stretches in a row / on one (1 A = 17.7 N = 4 lb for #25)
  static constexpr float DRAG_NEW_A = 0.7f;    // on a stretch not learned yet: this much over the average of the others
  static constexpr float LATE_S = 10.0f;       // a card report can come so late by radio (derail_watch.h uses the same)
  static constexpr uint32_t STALE_MS = 1500;   // no motor reading for so long: no correction

  void set_motor(float ohm, float v_per_fps) { ohm_ = ohm; k_ = v_per_fps; }
  bool ready() const { return ohm_ > 0 && k_ > 0; }
  // cold_pct = % slower at the same volts when quite cold, usual_w = the heat (watts) at which volts per ft/s was measured, tau_s = how slowly it warms up
  void set_warmth(float cold_pct, float usual_w, float tau_s) {
    usual_w_ = std::max(0.0f, usual_w);
    warm_ = usual_w_ > 0 ? std::max(0.0f, std::min(6.0f, cold_pct)) / 100.0f / usual_w_ : 0;
    if (heat_ms_ == 0) heat_ = usual_w_;  // after a restart nobody knows how warm it is: as usual
    tau_s_ = std::max(60.0f, tau_s);
  }
  // turns = "21.9-5.7:..,10.7-16.9:.." as for adaptive_cruise.h, only from-to is used here; ahead_ft = the locomotive is so far ahead of the reader
  void set_turns(const std::string &turns, float lap_ft, float ahead_ft) {
    turns_ = 0;
    lap_ = lap_ft;
    ahead_ = ahead_ft;
    for (size_t at = 0; lap_ > 0 && turns_ < MAX_TURNS && at < turns.size();) {
      float a, b;
      if (sscanf(turns.c_str() + at, " %f-%f", &a, &b) != 2) break;
      turn_[turns_++] = Turn{wrap_(a), wrap_(b)};
      at = turns.find(',', at);
      if (at == std::string::npos) break;
      at++;
    }
  }
  void set_turn_slip(float pct) { slip_ = std::max(0.0f, std::min(5.0f, pct)) / 100.0f; }  // % slower in a turn for each ft/s of speed
  void forget() {  // everything learned
    k_fix_ = ohm_fix_ = scale_ = 1;
    forget_pull();
    float was = trim_;
    lost();
    trim_ = was;  // cruise control switched off while moving: the correction fades with SLEW_V (tick), never in one step
  }
  // After a stop because of the pull: a stretch that really is heavier now (more cars) would stop the train there for ever
  void forget_pull() { for (auto &p : pull_) p = Pull{}; heavy_ = false; }
  void lost() {  // standing, reverse
    fps_ = want_ = trim_ = 0;
    has_ = false;
    away_();
  }
  void cut() { want_ = std::min(want_, 0.0f), trim_ = std::min(trim_, 0.0f); }  // a safety stop: any extra voltage off at once

  // A motor reading: supply volts and amps of the driver, volts the motor gets, wanted speed in ft/s, on = may correct now
  void on_motor(uint32_t now, float supply_v, float supply_a, float volts, float target, bool on) {
    if (!ready() || volts < 1.0f || !(supply_v > 5.0f) || std::isnan(supply_a)) return;
    float amps = std::max(0.0f, supply_v * supply_a - IDLE_W) / volts;
    warm_up_(now, amps);
    sum_a_ += amps;
    n_a_++;
    float part = part_(), all = part * volts / k_, lost = part * ohm_ * amps / k_;  // ft/s if nothing were lost in the motor / what is lost
    if (has_ && now - ms_ < STALE_MS) {
      all_ft_ += all * (now - ms_) / 1000.0f;
      lost_ft_ += lost * (now - ms_) / 1000.0f;
    } else {
      away_();
    }
    ms_ = now;
    has_ = true;
    all_ = all;
    lost_ = lost;
    fps_ = std::max(0.0f, k_fix_ * all - ohm_fix_ * lost);
    if (at_ >= 0 && has_ && now - at_ms_ < STALE_MS) at_ = wrap_(at_ + fps_ * (now - at_ms_) / 1000.0f);
    at_ms_ = now;
    if (all - lost > 0.02f) scale_ = fps_ / (all - lost);
    if (on && target > 0) want_ = clamp_(want_ + std::min(GAIN_MAX, GAIN_0 + GAIN_FPS * target) * (target - fps_) * k_ / (k_fix_ * part));
  }

  // Every control tick: the volts to add now. setting = the ramped speed setting in %: nothing while starting or stopping
  float tick(float dt, uint32_t now, bool on, float setting) {
    if (!on || !has_ || now - ms_ > STALE_MS) want_ = 0;
    if (!on || fabsf(setting - last_) > 0.01f) steady_ = false;  // speeding up takes amps too
    // Stopping downhill: volts taken away stay away while the setting falls. Given back at once they would first speed the train up
    bool stay = !on && trim_ < 0 && setting < last_;
    last_ = setting;
    if (!stay) trim_ += std::max(-SLEW_V * dt, std::min(SLEW_V * dt, want_ - trim_));
    return trim_ * std::max(0.0f, std::min(1.0f, (setting - 12.0f) / 6.0f));  // all of it from 18 % on: slow speeds need it most
  }

  // A card at the leading reader: i = its place in the track's list, next = no card missed since the one before,
  // ft = real distance from that one (0 = not known). True = the train drags
  // place = where that card lies in the lap (ft), below 0 = not known
  bool on_card(int i, bool next, float ft, uint32_t seen_ms, uint32_t now, float place = -1) {
    bool drags = pull_check_(i, next);
    distance_(ft, seen_ms, now);
    at_ = place >= 0 && lap_ > 0 ? wrap_(place + fps_ * std::max(0.0f, std::min(LATE_S, (int32_t) (now - seen_ms) / 1000.0f))) : -1;
    at_ms_ = now;
    return drags;
  }
  float over() const { return over_; }      // amps over normal on the last stretch
  float fps() const { return fps_; }        // speed now, by the motor, put right by the cards
  float scale() const { return scale_; }    // both corrections together, now: 1.02 = the motor alone would say 2 % too little
  float ohm_now() const { return ohm_ * ohm_fix_; }        // the motor's resistance, put right by the cards
  float v_per_fps_now() const { return k_ / k_fix_; }      // its volts per ft/s, put right by the cards
  float trim() const { return trim_; }      // volts added now
  float heat() const { return heat_; }      // watts, smoothed: how warm the motor should be
  float in_turn() const { return in_turn_(); }  // 0 = the locomotive is on a straight, 1 = in a turn
  float off() const { return off_; }        // last comparison with the cards: 1.02 = really 2 % faster than thought

 protected:
  static constexpr int MAX_TURNS = 32;
  static constexpr float SOFT_FT = 0.5f;       // into and out of a turn over this way, so the volts don't jump
  struct Turn { float from{0}, to{0}; };
  struct Pull { float a{0}; int n{0}; };
  bool pull_check_(int i, bool next) {
    bool ok = next && steady_ && n_a_ >= 2 && i >= 0 && i < MAX_CARDS, drags = false;
    float a = n_a_ > 0 ? sum_a_ / n_a_ : 0;
    sum_a_ = 0;
    n_a_ = 0;
    steady_ = true;
    over_ = 0;
    if (!ok) {
      heavy_ = false;
      return false;
    }
    Pull &p = pull_[i];
    if (p.n >= LEARNED) {
      over_ = a - p.a;
      drags = over_ > DRAG_ONE_A || (over_ > DRAG_A && heavy_);
      heavy_ = over_ > DRAG_A;
    } else {
      float sum = 0;
      int n = 0;
      for (auto &q : pull_) if (q.n > 0) sum += q.a, n++;
      if (n >= 4) over_ = a - sum / n;
      drags = over_ > DRAG_NEW_A;
      heavy_ = drags;
    }
    if (!heavy_) {
      if (p.n < LEARNED) p.a = (p.a * p.n + a) / (p.n + 1), p.n++;
      else p.a += (a - p.a) * 0.25f;  // follows slow changes: warming up, a longer train
    }
    return drags;
  }
  void distance_(float ft, uint32_t seen_ms, uint32_t now) {
    if (!has_) return;
    float late = std::max(0.0f, std::min(LATE_S, (int32_t) (now - seen_ms) / 1000.0f));
    float since = (int32_t) (now - ms_) / 1000.0f - late;  // from the last reading to the moment the card was seen
    float all = all_ft_ + all_ * since, lost = lost_ft_ + lost_ * since;
    if (from_ && ft > 0) {
      real_ft_ += ft;
      if (real_ft_ >= (learned_ ? std::max(FIRST_FT, std::min(LONG_FT, LONG_S * fps_)) : FIRST_FT)) {
        float a = all - start_all_, l = lost - start_lost_, went = k_fix_ * a - ohm_fix_ * l;
        float q = went > 0 ? real_ft_ / went : 0;  // over 1 = the motor says too little
        if (fabsf(q - 1.0f) < IGNORE) {
          float wa = a * OFF_K * OFF_K, wl = l * OFF_OHM * OFF_OHM, part = CARD_GAIN * (real_ft_ - went) / (a * wa + l * wl);
          k_fix_ = std::max(0.88f, std::min(1.12f, k_fix_ + part * wa));
          ohm_fix_ = std::max(0.6f, std::min(1.5f, ohm_fix_ - part * wl));
          learned_ = true;
        }
        off_ = q;
        real_ft_ = 0;
        start_all_ = all;
        start_lost_ = lost;
      }
      return;
    }
    from_ = true;
    real_ft_ = 0;
    start_all_ = all;
    start_lost_ = lost;
  }
  float wrap_(float x) const { x = fmodf(x, lap_); return x < 0 ? x + lap_ : x; }
  void warm_up_(uint32_t now, float amps) {  // also after standing for hours: then it is cold
    float s = heat_ms_ ? (now - heat_ms_) / 1000.0f : 0, left = std::exp(-s / tau_s_);
    heat_ = heat_ * left + (s < 5.0f ? std::min(10.0f, amps * amps * ohm_) * (1 - left) : 0.0f);
    heat_ms_ = now ? now : 1;
  }
  float in_turn_() const {
    float most = 0;
    if (at_ < 0) return 0;
    for (int i = 0; i < turns_; i++) {
      float len = wrap_(turn_[i].to - turn_[i].from), in = wrap_(at_ + ahead_ + SOFT_FT / 2 - turn_[i].from);  // ft since the soft start
      if (in < len + SOFT_FT) most = std::max(most, std::min(1.0f, std::min(in, len + SOFT_FT - in) / SOFT_FT));
    }
    return most;
  }
  float part_() const { return (1 + warm_ * (heat_ - usual_w_)) * (1 - std::min(0.1f, slip_ * fps_) * in_turn_()); }  // of what the volts say
  static float clamp_(float v) { return std::max(-DOWN_V, std::min(UP_V, v)); }
  void away_() { at_ = -1, steady_ = heavy_ = false, sum_a_ = n_a_ = 0, from_ = false, learned_ = false, real_ft_ = all_ft_ = lost_ft_ = start_all_ = start_lost_ = 0; }

  float ohm_{0}, k_{0}, scale_{1}, k_fix_{1}, ohm_fix_{1}, fps_{0}, all_{0}, lost_{0}, want_{0}, trim_{0}, off_{1};
  float all_ft_{0}, lost_ft_{0}, start_all_{0}, start_lost_{0}, real_ft_{0};
  float warm_{0}, usual_w_{0}, tau_s_{900}, heat_{0}, slip_{0}, lap_{0}, ahead_{0}, at_{-1};  // at_ = where the reader is, ft
  Turn turn_[MAX_TURNS];
  int turns_{0};
  uint32_t ms_{0}, heat_ms_{0}, at_ms_{0};
  Pull pull_[MAX_CARDS];
  float sum_a_{0}, over_{0}, last_{0};
  int n_a_{0};
  bool steady_{false}, heavy_{false};
  bool has_{false}, from_{false}, learned_{false};
};

}  // namespace train
