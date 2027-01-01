// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace api {
struct APIServer {
  bool is_connected_with_state_subscription() { return true; }
};
inline APIServer API;
inline APIServer *global_api_server = &API;
}  // namespace api
}  // namespace esphome
