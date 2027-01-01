// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace switch_ {
struct Switch {
  bool state{false};
  std::function<void(bool)> cb;
  void turn_on() {
    state = true;
    if (cb) cb(true);
  }
  void turn_off() {
    state = false;
    if (cb) cb(false);
  }
};
}  // namespace switch_
}  // namespace esphome
