// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// ============================================
// GARDEN TRAIN: the locomotive board (headlight + cab light + air sensor) on the train's radio. XIAO ESP32-S3 or C6.
// ============================================
// The locomotive board is NOT a car. It never pairs and never joins the brain's roster (car 1 must stay the front reader car).
// Both sides know each other by radio address from their yaml files: the brain's loco_mac, this board's brain_mac.
// The brain tells it which loco lamps are on (lamp channel 0 = headlight, 1 = cab light; each its own dimmable light in
// Home Assistant, level 0-255). A lit tender gets its own Car board, so nothing crosses the loco-tender joint for lamps.
//   - Every 2 s (+- 0.3 s) it sends the brain a heartbeat with the version of the last lamp message it applied, and its
//     readings (LocoBeat). If the version is not the brain's current one, the brain sends the lamps again. So a lost or
//     late message is put right within a few seconds, and nothing has to be sent more than once on purpose.
//   - The headlight is ON at start-up, and goes back ON if the brain is silent for 60 s (a restart, say), until the
//     brain's word arrives. The cab light starts OFF, takes the brain's (restored) setting a second or two later,
//     and keeps whatever it last had if the brain goes silent.
//   - Like a car, it has NO Wi-Fi day to day. The brain's "Loco Wi-Fi on for update" button turns it
//     on for 10 minutes. Without Wi-Fi the radio waits on channel 11 and hunts 11, 1, 6 when the brain is silent for 30 s.
#pragma once

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/espnow/espnow_component.h"
#include "esphome/components/output/float_output.h"
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif
#include "train_proto.h"

namespace train {

static const char *const LOCO_TAG = "loco";

class Loco {
 public:
  static Loco &get() {
    static Loco l;
    return l;
  }

  void bind(const std::string &brain_mac, esphome::output::FloatOutput *headlight,
            esphome::output::FloatOutput *cab_light) {
    headlight_out_ = headlight;
    cab_out_ = cab_light;
    unsigned v[6];
    char extra;
    brain_ok_ = sscanf(brain_mac.c_str(), " %x:%x:%x:%x:%x:%x %c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &extra) == 6;
    if (brain_ok_)
      for (int k = 0; k < 6; k++) brain_[k] = (uint8_t) v[k];
    else
      ESP_LOGE(LOCO_TAG, "brain_mac '%s' is not a radio address: headlight stays on, no radio", brain_mac.c_str());
  }

  // on_boot priority -200: after ESPHome's own setup (ESP-NOW starts at priority LATE).
  void setup() {
    boot_id_ = (uint16_t) (1 + esphome::random_uint32() % 65535);
    set_headlight_(255);   // full on at every start-up
    set_cab_(0);           // off until the brain says otherwise
    set_channel_(HOME_CHANNEL);
    next_beat_ms_ = esphome::millis() + 1000 + esphome::random_uint32() % 500;
    bound_ = true;
    if (brain_ok_) ESP_LOGI(LOCO_TAG, "Brain %s: headlight by radio", mac_str(brain_).c_str());
  }

  // Every ESP-NOW frame comes here (on_receive, on_broadcast and on_unknown_peer).
  bool on_frame(const uint8_t *src, const uint8_t *data, uint16_t size) {
    uint8_t type = check_frame(data, size);
    if (type == 0) return false;
    if (!brain_ok_ || memcmp(src, brain_, 6) != 0) return true;  // a train message, but not from our brain
    last_from_brain_ms_ = esphome::millis();
    from_brain_++;
    if (type == MSG_LIGHTS) {
      const Lights *l = reinterpret_cast<const Lights *>(data);
      set_headlight_(l->lamp[0]);  // 0-255, the brain's light already gamma-corrected
      set_cab_(l->lamp[1]);
      lights_ver_ = l->ver;
      train_running_ = size >= sizeof(LightsRun) && reinterpret_cast<const LightsRun *>(data)->running != 0;
    } else if (type == MSG_UPDATE) {
      start_update_mode_();
    }
    return true;
  }

  // Call every ~10 ms.
  void loop() {
    if (!bound_ || !brain_ok_) return;
    uint32_t now = esphome::millis();
    if (update_until_ms_ != 0 && (int32_t) (now - update_until_ms_) >= 0) {
      ESP_LOGW(LOCO_TAG, "Update time is over: restarting with Wi-Fi off");
      update_until_ms_ = 0;
      esphome::App.safe_reboot();
      return;
    }
    if (!peer_ok_) peer_ok_ = esphome::espnow::global_esp_now->add_peer(brain_) == ESP_OK;
    // Brain silent for 60 s: headlight back on (the start-up state), cab light left as it is; version 0 makes the
    // brain resend both when it is back.
    if (lights_ver_ != 0 && !brain_heard_(now, 60000)) {
      lights_ver_ = 0;
      set_headlight_(255);
      ESP_LOGW(LOCO_TAG, "No word from the brain for 60 s: headlight on until it answers");
    }
    if ((int32_t) (now - next_beat_ms_) < 0) return;
    next_beat_ms_ = now + 2000 - 300 + esphome::random_uint32() % 600;
    if (now >= 30000 && !brain_heard_(now, 30000)) hunt_step_();
    else if (brain_heard_(now, 10000)) hunt_pos_ = 0;
    if (!peer_ok_ || !limiter_.allow(now)) return;
    LocoBeat m{};
    fill_header(m.b.h, MSG_HEARTBEAT);
    m.b.seq = ++beat_seq_;
    m.b.lights_ver = lights_ver_;
    m.b.send_fails = send_fails_;
    m.b.uptime_s = now / 1000;
    m.b.boot_id = boot_id_;
    m.air_c10 = air_c10_;
    m.air_rh10 = air_rh10_;
    m.chip_c10 = chip_c10_;
    esp_err_t err = esphome::espnow::global_esp_now->send(brain_, reinterpret_cast<uint8_t *>(&m), sizeof(m),
                                                         [this](esp_err_t st) {
                                                           if (st == ESP_OK) last_delivered_ms_ = esphome::millis();
                                                           else send_fails_++;
                                                         });
    if (err != ESP_OK) send_fails_++;
  }

  // Readings for the brain (NAN = no reading)
  void set_air_c(float v) { air_c10_ = tenths_(v); }
  void set_air_rh(float v) { air_rh10_ = tenths_(v); }
  void set_chip_c(float v) { chip_c10_ = tenths_(v); }

  // For Home Assistant
  float headlight_pct() const { return headlight_ * 100.0f / 255.0f; }
  float cab_light_pct() const { return cab_ * 100.0f / 255.0f; }
  bool brain_answering() const { return brain_ok_ && brain_heard_(esphome::millis(), 10000); }
  // The board's own small LED: dark while the train runs, steady while it stands, blinking without a brain
  bool board_led(bool blink) const { return brain_answering() ? !train_running_ : blink; }
  uint16_t send_fails() const { return send_fails_; }
  uint32_t frames_from_brain() const { return from_brain_; }

  bool update_mode() const { return update_until_ms_ != 0; }

 private:
  static constexpr uint8_t HOME_CHANNEL = 11;                     // the house Wi-Fi channel, which the brain follows
  static constexpr uint32_t UPDATE_WINDOW_MS = 10 * 60 * 1000UL;  // update mode ends by itself after this (like a car)

  static int16_t tenths_(float v) { return std::isnan(v) ? LOCO_NO_READING : (int16_t) lroundf(v * 10.0f); }
  static bool wifi_on_() {
#ifdef USE_WIFI
    return esphome::wifi::global_wifi_component != nullptr && !esphome::wifi::global_wifi_component->is_disabled();
#else
    return false;
#endif
  }
  void start_update_mode_() {
#ifdef USE_WIFI
    if (wifi_on_()) return;  // already on (the brain repeats the message)
    update_until_ms_ = esphome::millis() + UPDATE_WINDOW_MS;
    if (update_until_ms_ == 0) update_until_ms_ = 1;
    ESP_LOGW(LOCO_TAG, "UPDATE from the brain: Wi-Fi on for 10 min, then back to the train's radio only");
    esphome::wifi::global_wifi_component->enable();
#endif
  }
  void set_channel_(uint8_t ch) {
    if (wifi_on_() || ch == channel_) return;  // with Wi-Fi on, ESP-NOW follows the Wi-Fi channel
    esphome::espnow::global_esp_now->set_wifi_channel(ch);
    esphome::espnow::global_esp_now->apply_wifi_channel();
    channel_ = ch;
  }
  void hunt_step_() {
    if (wifi_on_()) return;
    static const uint8_t HUNT[] = {11, 1, 6};
    uint8_t ch = HUNT[(hunt_pos_ / 3) % 3];  // three heartbeats on each channel
    hunt_pos_++;
    if (ch != channel_) ESP_LOGW(LOCO_TAG, "No word from the brain: trying channel %u", ch);
    set_channel_(ch);
  }

  bool brain_heard_(uint32_t now, uint32_t window_ms) const {
    return (last_from_brain_ms_ != 0 && now - last_from_brain_ms_ < window_ms) ||
           (last_delivered_ms_ != 0 && now - last_delivered_ms_ < window_ms);
  }
  void set_headlight_(uint8_t level) {
    headlight_ = level;
    if (headlight_out_ != nullptr) headlight_out_->set_level(level / 255.0f);
  }
  void set_cab_(uint8_t level) {
    cab_ = level;
    if (cab_out_ != nullptr) cab_out_->set_level(level / 255.0f);
  }

  esphome::output::FloatOutput *headlight_out_{nullptr}, *cab_out_{nullptr};
  uint8_t brain_[6]{0, 0, 0, 0, 0, 0};
  bool brain_ok_{false}, bound_{false}, peer_ok_{false};
  bool train_running_{false};  // the brain says Run is on
  uint8_t headlight_{255}, cab_{0};
  uint16_t boot_id_{0}, beat_seq_{0}, lights_ver_{0}, send_fails_{0};
  uint32_t next_beat_ms_{0}, last_from_brain_ms_{0}, last_delivered_ms_{0}, from_brain_{0};
  uint32_t update_until_ms_{0};
  int16_t air_c10_{LOCO_NO_READING}, air_rh10_{LOCO_NO_READING}, chip_c10_{LOCO_NO_READING};
  uint8_t channel_{0}, hunt_pos_{0};
  SendLimiter limiter_{5.0f, 5.0f};  // a heartbeat every 2 s needs far less
};

}  // namespace train
