// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace output {
struct BinaryOutput {
  bool on{false};
  void turn_on() { on = true; }
  void turn_off() { on = false; }
};
}  // namespace output
}  // namespace esphome
