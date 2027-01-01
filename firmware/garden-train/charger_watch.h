// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// ============================================
// GARDEN TRAIN: is the train on its charger? (used by brain_logic.h)
// ============================================
// Plain C++ on purpose (no ESPHome, no ESP-IDF), so it can be tested on a PC.
//
// The Main board has no "charger plugged in" input, so this works it out from the battery current (INA260 #1:
// + = the battery gives current, - = the battery is being charged):
//   - charger off: the pack feeds at least the brain itself, so the current is always clearly above 0;
//   - charging:    the current is negative;
//   - holding (pack at the charger's voltage): the charger feeds the train, the pack current is about 0.
// So "standing still and the pack gives less than CHARGER_MIN_A" = on the charger.
//
// It can NOT see a charger that is plugged in while the train's lights use more than the charger gives (the pack then
// helps out, current above 0). Charge with the lights off.
// It can NOT see a cable either whose charger is switched off or has ended its charge: then the pack feeds the train itself, and
// the train would drive away with the cable in. That is why Home Assistant checks the cable before Run (train_charging.yaml).
// While the motor runs nothing is judged: braking pushes current back into the pack too.
#pragma once

#include <cstdint>

namespace train {

class ChargerWatch {
 public:
  static constexpr int READINGS = 3;           // readings in a row (1 per second) before the answer changes
  static constexpr uint32_t STALE_MS = 3500;   // no reading for this long = unknown

  void set_min_discharge(float a) { min_a_ = a; }

  // Every INA260 #1 current reading (1 per second). driving = the motor has power.
  void reading(float amps, bool driving, uint32_t now_ms) {
    last_ms_ = now_ms;
    have_ = true;
    if (driving) {
      low_n_ = high_n_ = 0;
      return;
    }
    if (amps < min_a_) {
      high_n_ = 0;
      if (low_n_ < READINGS) low_n_++;
      if (low_n_ >= READINGS) state_ = ON_CHARGER;
    } else {
      low_n_ = 0;
      if (high_n_ < READINGS) high_n_++;
      if (high_n_ >= READINGS) state_ = CLEAR;
    }
  }

  bool on_charger() const { return state_ == ON_CHARGER; }

  // May a standing train start? Only after enough fresh readings that say "no charger".
  bool may_start(uint32_t now_ms) const { return state_ == CLEAR && low_n_ == 0 && have_ && now_ms - last_ms_ < STALE_MS; }

 private:
  enum State : uint8_t { UNKNOWN = 0, CLEAR, ON_CHARGER };
  State state_{UNKNOWN};
  float min_a_{0.012f};
  int low_n_{0}, high_n_{0};
  uint32_t last_ms_{0};
  bool have_{false};
};

}  // namespace train
