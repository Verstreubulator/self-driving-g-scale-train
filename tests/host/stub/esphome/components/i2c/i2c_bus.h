// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace esphome {
namespace i2c {
enum ErrorCode { ERROR_OK = 0 };
struct I2CBus {
  uint8_t r[8][2]{};
  ErrorCode write(uint8_t, const uint8_t *d, size_t) {
    r[d[0]][0] = d[1];
    r[d[0]][1] = d[2];
    return ERROR_OK;
  }
  ErrorCode write_readv(uint8_t, const uint8_t *reg, size_t, uint8_t *o, size_t) {
    o[0] = r[*reg][0];
    o[1] = r[*reg][1];
    return ERROR_OK;
  }
};
}  // namespace i2c
}  // namespace esphome
