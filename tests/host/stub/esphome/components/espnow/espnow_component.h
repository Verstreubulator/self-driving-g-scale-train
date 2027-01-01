// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vector>
namespace esphome {
namespace espnow {
inline const uint8_t ESPNOW_BROADCAST_ADDR[6] = {255, 255, 255, 255, 255, 255};
struct Now {
  esp_err_t add_peer(const uint8_t *) { return 0; }
  esp_err_t del_peer(const uint8_t *) { return 0; }
  std::vector<uint8_t> last;  // the last packet sent, for the tests
  esp_err_t send(const uint8_t *, const uint8_t *d, size_t n, std::function<void(esp_err_t)> cb) {
    last.assign(d, d + n);
    if (cb) cb(0);
    return 0;
  }
};
inline Now NOW;
inline Now *global_esp_now = &NOW;
}  // namespace espnow
}  // namespace esphome
