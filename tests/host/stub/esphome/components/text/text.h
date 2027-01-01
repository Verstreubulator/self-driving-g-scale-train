// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace text {
struct Text {
  std::string state;
  void publish_state(const std::string &s) { state = s; }
};
}  // namespace text
}  // namespace esphome
