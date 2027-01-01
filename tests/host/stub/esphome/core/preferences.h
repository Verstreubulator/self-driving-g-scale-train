// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
struct ESPPreferenceObject {
  template <class T>
  bool load(T *) {
    return false;
  }
  template <class T>
  bool save(const T *) {
    return true;
  }
};
struct Prefs {
  template <class T>
  ESPPreferenceObject make_preference(uint32_t) {
    return {};
  }
  bool sync() { return true; }
};
inline Prefs PREFS;
inline Prefs *global_preferences = &PREFS;
}  // namespace esphome
