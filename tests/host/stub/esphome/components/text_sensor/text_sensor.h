// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace text_sensor {
struct TextSensor {
  std::string state;
  void publish_state(const std::string &s) { state = s; }
};
}  // namespace text_sensor
}  // namespace esphome
