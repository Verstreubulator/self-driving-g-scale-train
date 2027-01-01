// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <functional>
extern uint64_t SIM_US;
extern bool SIM_LOG;
extern int SIM_FLT;
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 259
#define IRAM_ATTR
namespace esphome {
inline uint32_t millis() {
  return (uint32_t)(SIM_US / 1000);
}
inline uint32_t random_uint32() {
  return 123456;
}
}  // namespace esphome
inline int64_t esp_timer_get_time() {
  return (int64_t)SIM_US;
}
