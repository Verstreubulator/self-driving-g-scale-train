// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
enum gpio_num_t { GPIO_NUM_NC = -1, GPIO_NUM_1 = 1 };
enum { GPIO_MODE_INPUT, GPIO_PULLUP_DISABLE, GPIO_PULLUP_ENABLE, GPIO_PULLDOWN_DISABLE, GPIO_INTR_NEGEDGE };
struct gpio_config_t {
  uint64_t pin_bit_mask;
  int mode, pull_up_en, pull_down_en, intr_type;
};
inline esp_err_t gpio_config(const gpio_config_t*) {
  return 0;
}
inline esp_err_t gpio_install_isr_service(int) {
  return 0;
}
inline esp_err_t gpio_isr_handler_add(gpio_num_t, void (*)(void*), void*) {
  return 0;
}
inline int gpio_get_level(gpio_num_t) {
  return SIM_FLT;
}
inline esp_err_t gpio_set_level(gpio_num_t, int) {
  return 0;
}
