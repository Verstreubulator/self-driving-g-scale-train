// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
struct SimTimer {};
typedef SimTimer *esp_timer_handle_t;
struct esp_timer_create_args_t {
  void (*callback)(void *);
  void *arg;
  const char *name;
  bool skip_unhandled_events;
  int dispatch_method;
};
inline esp_err_t esp_timer_create(const esp_timer_create_args_t *, esp_timer_handle_t *) {
  return 0;
}
inline esp_err_t esp_timer_start_periodic(esp_timer_handle_t, uint64_t) {
  return 0;
}
