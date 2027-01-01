// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// "Stop at charging point" and "Stop at maintenance point": the train slows down at one card and stops on
// another, by itself (no Home Assistant needed). Each place has its own three cards; below, "charging point" stands for either.
// No hardware in here, so it can be tested on a PC.
//   ARMED    a person asked for it; the train keeps its speed until the leading reader sees the slow-down card
//            Over 70 %: at the early slow-down card (a card about 9 ft before) it first eases down to 70 %
//   SLOWING  down to the crawl speed, then on until the leading reader sees the charging-point card
//   BRAKING  firm stop (from the crawl only a couple of inches); then DONE: the brain turns Run off
// Missed cards: charging-point card not seen within crawl_limit_ms() of the slow-down card = stop anyway (LOST).
//   Too fast at the slow-down card, because the stop was asked for after the early card: one more lap, then the normal way
//   (once; without an early card that is read, the second time slow down from there anyway).
//   Slow-down card missed = the charging-point card goes by at speed: one more lap; the second time, stop there (long stop).
#pragma once
#include <cstdint>

namespace train {

class StationStop {
 public:
  enum State : uint8_t { IDLE, ARMED, SLOWING, BRAKING };
  enum Result : uint8_t { NONE, AT_POINT, LATE, LOST };
  enum Place : uint8_t { CHARGING, MAINTENANCE, PLACES };
  // Time allowed from the slow-down card to the charging point: 16 s at a 36 % crawl, longer for a slower one. The speed grows
  // with the points above the 13.6 % where the motor stops turning the wheels (demo_run.h).
  // Measured 25 Dec 2026 (8.5 ft, 25 %; when 100 % was still 18 V): 9 s from 70 %, 13 s from 45 % (percent of 18 V)
  uint32_t crawl_limit_ms() const { return (uint32_t) (355000.0f / (crawl_ > 18.0f ? crawl_ - 13.6f : 4.4f)); }
  static constexpr float SLOW_DECEL = 10.0f;         // % per second down to the crawl: the standard rate for every train
  static constexpr float EARLY_PCT = 70.0f;          // from here the slow-down card is far enough away for the standard rate
  static constexpr float SLOW_MAX_S = 4.5f;          // the crawl is reached within this time
  static constexpr float STOP_DECEL = 74.0f;         // only from the crawl: a stop in the same place every time (12 V per second at 15.84 V = 100 %)

  void set_stop_card(uint32_t c, Place p = CHARGING) { cards_[p].stop = c; }
  void set_slow_card(uint32_t c, Place p = CHARGING) { cards_[p].slow = c; }
  void set_early_card(uint32_t c, Place p = CHARGING) { cards_[p].early = c; }  // 0 = none
  void set_crawl(float pct) { crawl_ = pct; }

  uint32_t stop_card(Place p) const { return cards_[p].stop; }
  uint32_t slow_card(Place p) const { return cards_[p].slow; }
  Place place() const { return place_; }  // where it is going, or where it went last
  float crawl() const { return crawl_; }
  bool ready(Place p = CHARGING) const { return cards_[p].stop != 0 && cards_[p].slow != 0 && cards_[p].stop != cards_[p].slow; }
  // Asked for the other place while on the way to one: go to the other one instead (not once it is braking on the card)
  bool arm(Place p = CHARGING) {
    if (!ready(p)) return false;
    if (state_ == IDLE || (p != place_ && state_ != BRAKING)) {
      place_ = p;
      state_ = ARMED;
      passes_ = 0;
      early_ = false;
      again_ = false;
      skipped_ = false;
      result_ = NONE;
    }
    return true;
  }
  void cancel() { state_ = IDLE; }  // Run off, any safety stop, a direction change, or the person's own "off"

  // A card seen by the leading reader
  void on_card(uint32_t card, uint32_t now) {
    const Cards &c = cards_[place_];
    if (state_ == ARMED) {
      if (card == c.slow && !early_ && !again_ && c.early != 0 && duty_ > EARLY_PCT + 2.0f) {
        again_ = skipped_ = true;  // too fast to stop from here: next time round
      } else if (card == c.slow) {
        state_ = SLOWING;
        slow_ms_ = now;
        slow_from_ = 0.0f;
      } else if (card == c.early && card != 0) {
        early_ = true;
      } else if (card == c.stop) {
        early_ = false;
        if (skipped_) skipped_ = false;  // on purpose, not a missed card
        else if (++passes_ >= 2) {
          state_ = BRAKING;
          result_ = LATE;
        }
      }
    } else if (state_ == SLOWING && card == c.stop) {
      state_ = BRAKING;
      result_ = AT_POINT;
    }
  }
  // Every control tick. True once, when the train has come to rest: the brain then turns Run off.
  bool tick(uint32_t now, float duty) {
    duty_ = duty;
    if (state_ == SLOWING && slow_from_ == 0.0f) slow_from_ = duty;
    // signed: a card can be stamped a few ms after this tick's own clock reading
    if (state_ == SLOWING && (int32_t) (now - slow_ms_) > (int32_t) crawl_limit_ms()) {
      state_ = BRAKING;
      result_ = LOST;
    }
    if (state_ == BRAKING && duty <= 0.0f) {
      state_ = IDLE;
      return true;
    }
    return false;
  }

  float limit(float target) const {
    if (state_ == BRAKING) return 0.0f;
    if (state_ == ARMED && early_) return target > EARLY_PCT ? EARLY_PCT : target;
    return state_ == SLOWING && target > crawl_ ? crawl_ : target;
  }
  // The slow-down rate to use now, or 0 = not ours
  float decel(float duty) const {
    // still well over 70 % at the slow-down card (early card missed, or none): faster than the standard, or the crawl
    // would come too late for the charging-point card
    if (state_ == SLOWING) return slow_from_ - crawl_ > SLOW_DECEL * SLOW_MAX_S ? (slow_from_ - crawl_) / SLOW_MAX_S : SLOW_DECEL;
    if (state_ == BRAKING) return duty > crawl_ + 5.0f ? SLOW_DECEL : STOP_DECEL;
    return 0.0f;
  }
  State state() const { return state_; }
  Result result() const { return result_; }
  bool active() const { return state_ != IDLE; }
  bool active(Place p) const { return state_ != IDLE && place_ == p; }

 protected:
  struct Cards { uint32_t stop{0}, slow{0}, early{0}; };
  Cards cards_[PLACES];
  Place place_{CHARGING};
  uint32_t slow_ms_{0};
  float duty_{0.0f};
  bool early_{false};
  bool again_{false}, skipped_{false};  // slow-down card passed too fast: a lap more was asked for / its stop card is still to come
  float crawl_{25.0f}, slow_from_{0.0f};
  uint8_t passes_{0};
  State state_{IDLE};
  Result result_{NONE};
};

}  // namespace train
