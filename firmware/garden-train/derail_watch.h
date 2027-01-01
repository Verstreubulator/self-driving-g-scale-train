// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// Derailment watch: is the train as fast as it should be, from card to card?
// A derailed locomotive drags: the train gets slower and slower, but the cards are still read, so the "front reader is
// silent" rule notices it only once the train is stuck (seen on my test oval, 25-26 Dec 2026).
// How: from the motor setting and the normal lap times it adds up how far the train should have come since the last card,
// and compares that with the real distance between the two cards. Every stretch learns its own normal value (curves,
// slopes, a card that lies a little off), so only a CHANGE counts. Both reader cars are watched, each for itself.
// No hardware in here, so it can be tested on a PC with recorded laps.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace train {

class DerailWatch {
 public:
  enum Event : uint8_t { OK = 0, SLOW, OVERDUE };
  // Cards move (loose under the track) and are never put back exactly: two neighbours may each lie 3 in off, in opposite
  // directions (a few inches). That much extra distance never counts as slow.
  static constexpr float SHIFT_FT = 0.5f;
  static constexpr float LIMIT = 1.10f;       // BOTH reader cars this much slower than normal = derailed. A card read a
                                              // little late shows on one reader only (seen: 0.4 s, 26 Dec 2026)
  static constexpr float LIMIT_ONE = 1.45f;   // one reader alone, also for a stretch not learned yet or while speeding up
  static constexpr float OVERDUE_FT = 7.5f;   // no card at all: at least this far, so two missed cards in a row on a track
                                              // with cards every 2-3 ft are not a derailment
  static constexpr int LEARNED = 3;           // passes before LIMIT is used
  // "Normal" is learned at one speed, and the lap times it is compared with are not equally right at every speed. Learned at
  // another speed (this many times faster or slower) = not known: LIMIT_ONE until it is learned again. Without this, going from
  // 15 % straight to 85 % looked like a derailment.
  static constexpr float OTHER_SPEED = 1.5f;
  static constexpr int MAX_CARDS = 128, READERS = 2;

  // "5660035:0,5610768:2.8,..." = card : feet from the first card, in driving order; lap_ft = the whole lap
  // false = a typing error (or feet that don't rise, a card twice, or a card beyond the lap): the whole list is not used, half a list would be worse
  bool set_track(const std::string &cards, float lap_ft) {
    n_ = 0;
    lap_ft_ = lap_ft;
    const char *p = cards.c_str();
    unsigned long card;
    float ft;
    int used;
    while (n_ < MAX_CARDS && sscanf(p, " %lu : %f %n", &card, &ft, &used) == 2) {
      if (ft < 0 || ft >= lap_ft || (n_ > 0 && ft <= at_[n_ - 1]) || place(card) >= 0) break;
      card_[n_] = card;
      at_[n_++] = ft;
      p += used;
      if (*p != ',') break;
      p++;
    }
    bool ok = *p == 0;
    if (!ok) n_ = 0;
    for (auto &r : k_) for (int i = 0; i < MAX_CARDS; i++) r[i] = Learned{};
    reset();
    return ok;
  }
  bool ready() const { return n_ >= 2 && lap_ft_ > 0; }
  void reset() {  // standing still, reverse, a safety stop
    for (auto &r : rd_) r = Reader{};
    speed_fps_ = 0;
    ratio_ = 0;
  }

  // Every control tick while driving forward. lap_s = normal lap time at the voltage the motor really gets, cruise control
  // included (0 = as good as standing): extra voltage must not hide a train that drags.
  // steady = the motor setting is not changing. wanted_lap_s = lap time at the speed that cruise control holds (0 = no cruise control by
  // speed): the way driven without a card is counted with it. The volts would count too little downhill and too much uphill.
  Event tick(float dt, float lap_s, bool steady, float wanted_lap_s = 0) {
    if (!ready()) return OK;
    fps_ = lap_s > 0 ? lap_ft_ / lap_s : 0;
    float ft = fps_ * dt, quiet = wanted_lap_s > 0 ? lap_ft_ / wanted_lap_s * dt : ft;
    bool all_over = true;
    for (auto &r : rd_) {
      r.ft += ft;
      r.quiet += quiet;
      if (!steady) r.steady = false;
      // one card may be missed: the card after it is overdue
      float limit = r.i < 0 ? farthest_two_() : dist_(r.i, (r.i + 2) % n_);
      if (n_ == 2 && r.i >= 0) limit = lap_ft_;
      limit = std::max(limit, OVERDUE_FT);
      if (r.quiet < limit * 1.25f + 1.0f) all_over = false;
    }
    return all_over ? OVERDUE : OK;
  }

  // A card seen by a reader car (0 = leading, 1 = the other end). seen_ms = when it came in range, now_ms = when the report
  // arrived by radio (0 = at once): what the train did in between belongs to the next stretch, not to this one.
  Event on_card(int reader, uint32_t card, uint32_t seen_ms, uint32_t now_ms = 0) {
    if (!ready() || reader < 0 || reader >= READERS) return OK;
    int i = index_(card);
    if (i < 0) return OK;  // not one of this track's cards
    Reader &r = rd_[reader];
    int32_t late_ms = now_ms != 0 ? (int32_t) (now_ms - seen_ms) : 0;
    float late_ft = late_ms > 0 ? std::min(r.ft, fps_ * std::min(late_ms, (int32_t) 10000) / 1000.0f) : 0;
    r.ft -= late_ft;
    Event ev = OK;
    if (r.i >= 0 && r.i != i && (int32_t) (seen_ms - r.ms) > 200) {
      float real = dist_(r.i, i);
      float q = r.ft / real;
      if (reader == 0) speed_fps_ = real / ((seen_ms - r.ms) / 1000.0f);
      bool next = i == (r.i + 1) % n_;  // no card missed in between
      Learned &k = k_[reader][i];
      bool same = k.n == 0 || (fps_ < k.fps * OTHER_SPEED && fps_ * OTHER_SPEED > k.fps);
      bool known = next && k.n >= LEARNED && r.steady && same;
      ratio_ = known ? q / k.q : q;
      const Reader &o = rd_[1 - reader];
      float normal = known ? real * k.q : real;
      r.slow = known && r.ft > normal * LIMIT + SHIFT_FT;
      if (r.ft > normal * LIMIT_ONE + SHIFT_FT || (r.slow && o.slow)) ev = SLOW;
      else if (next && r.steady && !r.slow) {
        if (!same) k = Learned{};
        k.fps = fps_;
        if (k.n < LEARNED) k.q = (k.q * k.n + q) / (k.n + 1), k.n++;
        else k.q += (q - k.q) * 0.25f;  // follows changes: a tired battery, a card that crept along or was put back
      }
    }
    if (r.i != i || r.ft > 1.0f) r = Reader{i, seen_ms, late_ft, true, r.slow, late_ft};
    else r.ft += late_ft;
    return ev;
  }
  // Longest normal time without a card at this lap time: one card missed, 20 % extra. For "Front reader timeout": at low speed
  // the way from card to card alone can take longer than the 10 s set there. 0 = not known.
  float quiet_s(float lap_s) const {
    if (!ready() || !(lap_s > 0)) return 0;
    return std::min(farthest_two_() * 1.2f / lap_ft_ * lap_s, 120.0f);
  }
  // The track itself, for the cruise control (cruise.h)
  int count() const { return n_; }
  float lap_ft() const { return lap_ft_; }
  int place(uint32_t card) const { return index_(card); }  // -1 = not one of this track's cards
  float at(int i) const { return i >= 0 && i < n_ ? at_[i] : 0.0f; }  // feet from the first card
  float distance(int a, int b) const { return dist_(a, b); }
  float speed_fps() const { return speed_fps_; }  // measured between the last two cards
  float ratio() const { return ratio_; }          // last stretch: 1.00 = as fast as normal, 1.20 = 20 % more time than normal

 protected:
  struct Learned { float q{1}; int n{0}; float fps{0}; };  // fps = the speed it was learned at (from the lap times)
  struct Reader { int i{-1}; uint32_t ms{0}; float ft{0}; bool steady{false}, slow{false}; float quiet{0}; };  // quiet = feet without a card, for OVERDUE
  int index_(uint32_t c) const {
    for (int i = 0; i < n_; i++) if (card_[i] == c) return i;
    return -1;
  }
  float dist_(int a, int b) const {
    float d = at_[b] - at_[a];
    return d > 0 ? d : d + lap_ft_;
  }
  float farthest_two_() const {
    float m = 0;
    for (int i = 0; i < n_; i++) m = std::max(m, n_ == 2 ? lap_ft_ : dist_(i, (i + 2) % n_));
    return m;
  }

  uint32_t card_[MAX_CARDS]{};
  float at_[MAX_CARDS]{}, lap_ft_{0}, speed_fps_{0}, ratio_{0}, fps_{0};  // fps_ = as fast as it should be now
  int n_{0};
  Learned k_[READERS][MAX_CARDS];
  Reader rd_[READERS];
};

}  // namespace train
