// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace output {
struct FloatOutput {
  float level{0};
  void set_level(float v) { level = v; }
};
}  // namespace output
}  // namespace esphome
