// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#define SIMLOG(t, ...)                     \
  do {                                     \
    if (SIM_LOG) {                         \
      printf("   %8.1f s ", SIM_US / 1e6); \
      printf(__VA_ARGS__);                 \
      puts("");                            \
    }                                      \
  } while (0)
#define ESP_LOGI(t, ...) SIMLOG(t, __VA_ARGS__)
#define ESP_LOGW(t, ...) SIMLOG(t, __VA_ARGS__)
#define ESP_LOGE(t, ...) SIMLOG(t, __VA_ARGS__)
#define ESP_LOGD(t, ...) SIMLOG(t, __VA_ARGS__)
