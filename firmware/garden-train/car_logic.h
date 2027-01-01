// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// ============================================
// GARDEN TRAIN: the Car board's logic. It runs on a XIAO ESP32-C6 in every car that has electronics.
// ============================================
// STATUS, 31 Dec 2026: runs on my real train. One train, one indoor test track, about 5,800 laps in a week.
//
// A car decides nothing about movement; that is the Main board's job (the "brain"). A car:
//   - pairs with one brain (it broadcasts HELLO and gets a WELCOME) and remembers it. A paired car never joins another
//     brain: it is freed only by its own brain ("Forget all cars") or by holding the XIAO's BOOT button for 5 s;
//   - sends a heartbeat about every 2 s, and goes quiet (one message per 10 s) when its brain is gone;
//   - reports every track tag its reader sees, with the time since the tag came in range, again and again until the
//     brain confirms it. The radio stays silent while a tag is being read, so it can't disturb the reader;
//   - shows what the brain's MSG_LIGHTS says on its 16 lamp outputs and its light strip, within what the car's 5 V
//     supply can give (0.6 A, of which the electronics take about 0.15 A);
//   - flashes every lamp for about a second at power-up. That is on purpose: no flash = no power reached the car;
//   - keeps Wi-Fi OFF, so the cars don't fill up the house network, and uses only the direct radio (ESP-NOW). On a
//     message from its brain it turns Wi-Fi on for an update, and restarts with Wi-Fi off after 10 minutes without one.
//
// TIR = "tag in range", a signal from the tag reader that rises the moment a tag is close enough.
#pragma once

#include "esphome/core/defines.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "esphome/components/espnow/espnow_component.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/light/light_state.h"
#include "train_proto.h"
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

#include <esp_attr.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace train {

static const char *const CAR_TAG = "car";

class Car {
 public:
  static Car &get() {
    static Car c;
    return c;
  }

  // budget_ma: lamps + strip current this car may draw from +5V_C. strip_full_ma: the plain strip's current at 100 %.
  // num_leds: addressable pixels configured (the cap assumes all of them are fitted).
  void bind(const std::array<esphome::output::FloatOutput *, 16> &lamps, esphome::output::FloatOutput *plain,
            esphome::light::LightState *strip, int num_leds, float budget_ma, float strip_full_ma, gpio_num_t tir_gpio,
            gpio_num_t boot_gpio) {
    lamps_ = lamps;
    plain_ = plain;
    strip_ = strip;
    num_leds_ = num_leds;
    budget_ma_ = budget_ma;
    strip_full_ma_ = strip_full_ma;
    tir_gpio_ = tir_gpio;
    boot_gpio_ = boot_gpio;
  }
  // Which lamp outputs have a lamp on them (bit n = output n, as on the board). Only these count against the 5 V budget.
  // Not known = all 16 count.
  void set_lamps_fitted(uint32_t mask) { lamps_fitted_ = (uint16_t) mask; }
  // The most the plain strip output may give while it can be dimmed, 0-1: 0.70 for the COB strips, set per car.
  void set_plain_max(float duty) { plain_max_duty_ = std::clamp(duty, 0.0f, 1.0f); }

  // on_boot priority -200: after ESPHome's own setup (ESP-NOW starts at priority LATE).
  void setup() {
    boot_id_ = (uint16_t) (1 + esphome::random_uint32() % 65535);
    pref_ = esphome::global_preferences->make_preference<Stored>(0x47544341UL /* "GTCA" */);
    Stored s{};
    if (pref_.load(&s) && mac_valid(s.brain)) {
      memcpy(brain_, s.brain, 6);
      paired_ = true;
      ESP_LOGI(CAR_TAG, "Paired brain %s (from flash)", mac_str(brain_).c_str());
    } else {
      ESP_LOGI(CAR_TAG, "Not paired: sending HELLO until a brain in pairing mode answers");
    }
    peer_ok_ = false;  // added in loop() once ESP-NOW accepts it
    channel_ = 0;      // force it: with a wifi: block (off at boot) ESPHome starts ESP-NOW without a channel
    set_channel_(HOME_CHANNEL);
    next_beat_ms_ = esphome::millis() + 500 + esphome::random_uint32() % 500;

    // TIR (D8) has its own interrupt: the time stamp is exact and starts the radio silence for the reader.
    gpio_config_t io{};
    io.pin_bit_mask = 1ULL << tir_gpio_;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_POSEDGE;
    gpio_config(&io);
    esp_err_t e = gpio_install_isr_service(0);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) ESP_LOGE(CAR_TAG, "GPIO interrupt service failed (%d)", e);
    gpio_isr_handler_add(tir_gpio_, &Car::tir_isr_, this);

    // XIAO BOOT button (read only while running; it matters to the chip only at reset)
    gpio_config_t bt{};
    bt.pin_bit_mask = 1ULL << boot_gpio_;
    bt.mode = GPIO_MODE_INPUT;
    bt.pull_up_en = GPIO_PULLUP_ENABLE;
    bt.pull_down_en = GPIO_PULLDOWN_DISABLE;
    bt.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&bt);
    bound_ = true;
  }

  // Every ESP-NOW frame for this car comes here (on_receive, on_broadcast and on_unknown_peer).
  bool on_frame(const uint8_t *src, const uint8_t *data, uint16_t size) {
    uint8_t type = check_frame(data, size);
    if (type == 0) return false;
    uint32_t now = esphome::millis();
    if (type == MSG_WELCOME) {
      const Welcome *w = reinterpret_cast<const Welcome *>(data);
      bool same = paired_ && memcmp(src, brain_, 6) == 0;
      if (paired_ && !same) {  // a paired car is never taken by another brain
        ESP_LOGW(CAR_TAG, "WELCOME from another brain %s ignored (this car is paired)", mac_str(src).c_str());
        return true;
      }
      if (!same) {
        memcpy(brain_, src, 6);
        paired_ = true;
        Stored s{};
        memcpy(s.brain, brain_, 6);
        pref_.save(&s);
        esphome::global_preferences->sync();
        peer_ok_ = esphome::espnow::global_esp_now->add_peer(brain_) == ESP_OK;
      }
      train_ = w->train;
      index_ = w->index;
      count_ = w->count;
      last_from_brain_ms_ = now;
      ESP_LOGI(CAR_TAG, "WELCOME: train %u, car %u of %u, brain %s", train_, index_ + 1, count_,
               mac_str(brain_).c_str());
      next_beat_ms_ = now + 200;  // say hello properly right away
      return true;
    }
    if (!paired_ || memcmp(src, brain_, 6) != 0) return true;  // ours, but not from our brain: ignore
    last_from_brain_ms_ = now;
    if (type == MSG_TAG_ACK) {
      const TagAck *a = reinterpret_cast<const TagAck *>(data);
      for (auto &r : reports_)
        if (r.active && r.seq == a->seq) r.active = false;
    } else if (type == MSG_LIGHTS) {
      apply_lights_(*reinterpret_cast<const Lights *>(data));
      train_running_ = size >= sizeof(LightsRun) && reinterpret_cast<const LightsRun *>(data)->running != 0;
    } else if (type == MSG_RELEASE) {
      ESP_LOGI(CAR_TAG, "RELEASE from my brain: unpaired");
      forget_brain_();
    } else if (type == MSG_UPDATE) {
      start_update_mode_(now);
    }
    return true;
  }

  // Full tag ID from the rdm6300 parser (UART on D7).
  void on_tag(uint32_t tag) {
    uint32_t now_ms = esphome::millis();
    uint32_t now_us = (uint32_t) esp_timer_get_time();
    tags_read_++;
    tir_edge_ = false;              // this read's TIR edge is used up: the quiet time ends 50 ms after the ID
    quiet_until_ms_ = (now_ms + 50) | 1;  // the radio silence ends 50 ms after the full ID
    if (tag == last_tag_ && now_ms - last_tag_ms_ < 1000) return;  // same tag again while still over it
    last_tag_ = tag;
    last_tag_ms_ = now_ms;
    uint32_t rise = tir_rise_us_;
    uint32_t since_rise = now_us - rise;
    bool rise_ok = rise != 0 && since_rise < 2000000UL;  // TIR rose within the last 2 s: time the tag from the rise
    Report *slot = nullptr;
    for (auto &r : reports_)
      if (!r.active) {
        slot = &r;
        break;
      }
    if (slot == nullptr) {  // all 8 waiting: drop the oldest (counted)
      slot = &reports_[0];
      for (auto &r : reports_)
        if (r.first_ms < slot->first_ms) slot = &r;
      tags_dropped_++;
    }
    slot->active = true;
    slot->seq = ++tag_seq_;
    if (tag_seq_ == 0) slot->seq = tag_seq_ = 1;
    slot->tag = tag;
    slot->seen_us = rise_ok ? rise : now_us;
    slot->read_ms = rise_ok ? since_rise / 1000 : 0;
    slot->first_ms = now_ms;
    slot->last_sent_ms = 0;
    ESP_LOGI(CAR_TAG, "Tag %u (read took %u ms) -> report #%u", (unsigned) tag, (unsigned) slot->read_ms,
             (unsigned) slot->seq);
  }

  void set_carline(float volts) { carline_mv_ = volts > 0 ? (uint16_t) (volts * 1000.0f) : 0; }

  // Call every ~10 ms.
  void loop() {
    if (!bound_) return;
    uint32_t now = esphome::millis();
    // lamps off about 1 s after power-up unless the brain's lights have arrived (the flash stays)
    if (!lights_applied_ && !lamps_cleared_ && now >= 1000) {
      for (auto *l : lamps_)
        if (l != nullptr) l->set_level(0);
      if (plain_ != nullptr) plain_->set_level(0);
      lamps_cleared_ = true;
    }
    if (paired_ && !peer_ok_) peer_ok_ = esphome::espnow::global_esp_now->add_peer(brain_) == ESP_OK;
    // Update mode over without an update: restart, which brings the car back with Wi-Fi off
    if (update_until_ms_ != 0 && (int32_t) (now - update_until_ms_) >= 0) {
      ESP_LOGW(CAR_TAG, "Update window over without an update: restarting with Wi-Fi off");
      update_until_ms_ = 0;
      esphome::App.safe_reboot();
    }
    // BOOT button held 5 s: forget the brain (to move this car to another train when its old brain is gone)
    if (gpio_get_level(boot_gpio_) == 0) {
      if (boot_down_ms_ == 0) boot_down_ms_ = now;
      if (!boot_done_ && now - boot_down_ms_ > 5000) {
        boot_done_ = true;
        ESP_LOGI(CAR_TAG, "BOOT button held 5 s: unpaired");
        forget_brain_();
      }
    } else {
      boot_down_ms_ = 0;
      boot_done_ = false;
    }
    // A tag came in range: no sends until 50 ms after its ID, at most 100 ms. 0 = not quiet: the clock runs over after 24.9
    // days, so an old end time must not stay behind. A car standing at the very edge of a card, where the signal comes and
    // goes, is quiet for 1 s at most: the brain must go on hearing it.
    if (tir_edge_) {
      tir_edge_ = false;
      uint32_t until = (now + 100) | 1;
      if (quiet_until_ms_ == 0 || ((int32_t) (until - quiet_until_ms_) > 0 && now - quiet_from_ms_ < 1000)) quiet_until_ms_ = until;
    }
    if (quiet_until_ms_ != 0) {
      if (quiet_from_ms_ == 0) quiet_from_ms_ = now | 1;
      if ((int32_t) (now - quiet_until_ms_) < 0) return;
      quiet_until_ms_ = 0;
      quiet_from_ms_ = 0;
    }
    // 1. Tag reports: first send once the quiet time is over, then every 150 ms until acked, give up after 10 s.
    if (paired_) {
      for (auto &r : reports_) {
        if (!r.active) continue;
        if (now - r.first_ms > 10000) {
          r.active = false;
          tags_dropped_++;
          ESP_LOGW(CAR_TAG, "Tag report #%u given up after 10 s", (unsigned) r.seq);
          continue;
        }
        if (r.last_sent_ms != 0 && now - r.last_sent_ms < 150) continue;
        if (!limiter_.allow(now)) return;
        Tag m{};
        fill_header(m.h, MSG_TAG);
        m.seq = r.seq;
        m.tag = r.tag;
        m.age_us = (uint32_t) esp_timer_get_time() - r.seen_us;
        m.read_ms = r.read_ms;
        m.boot_id = boot_id_;
        r.last_sent_ms = now;
        send_(brain_, reinterpret_cast<uint8_t *>(&m), sizeof(m));
      }
    }
    // 2. Heartbeat (paired) or HELLO (unpaired / brain gone a minute).
    // Reader car on the move: a message just before a card can spoil the read (radio noise on the reader's supply), and
    // the quiet time starts only once the reader has noticed the card. So send right after a card, while the next one
    // is still far away; without a card after 3 s at the latest (the brain stops the train after 6 s of silence).
    bool moving = last_tag_ms_ != 0 && now - last_tag_ms_ < 5000;
    if (moving && paired_ && last_beat_ms_ != 0) {
      bool after_card = now - last_tag_ms_ < 400 && now - last_beat_ms_ > 800;
      if (!after_card && now - last_beat_ms_ < 3000) return;
    } else if ((int32_t) (now - next_beat_ms_) < 0) {
      return;
    }
    bool present = paired_ && brain_present_(now, 10000);
    uint32_t period = (present || now < 20000) ? 2000 : 10000;  // quiet when nobody answers
    next_beat_ms_ = now + period - 300 + esphome::random_uint32() % 600;  // a random +-0.3 s, so the cars don't all send at once
    // A PAIRED car that has heard nothing from its brain for 30 s tries the next channel before each (10 s)
    // heartbeat: 11 first, then 1, 6, 11 ... It stays on the channel where its brain answers.
    if (paired_ && now >= 30000 && !brain_present_(now, 30000)) hunt_step_();
    else if (present && hunting_) {
      hunting_ = false;
      hunt_pos_ = 0;
      ESP_LOGI(CAR_TAG, "Brain found on channel %u", channel_);
    }
    if (!limiter_.allow(now)) return;
    if (paired_) {
      Heartbeat m{};
      fill_header(m.h, MSG_HEARTBEAT);
      m.seq = ++beat_seq_;
      last_beat_ms_ = now;
      m.carline_mv = carline_mv_;
      m.lights_ver = lights_ver_;
      m.send_fails = send_fails_;
      m.tags_dropped = tags_dropped_;
      m.uptime_s = now / 1000;
      m.tags_read = tags_read_;
      m.boot_id = boot_id_;
      m.lights_ma = (uint16_t) lights_ma_;
      send_(brain_, reinterpret_cast<uint8_t *>(&m), sizeof(m));
    }
    if (!paired_ || !brain_present_(now, 60000)) {
      Hello m{};
      fill_header(m.h, MSG_HELLO);
      m.uptime_s = now / 1000;
      m.boot_id = boot_id_;
      m.paired = paired_ ? 1 : 0;  // other brains never take a paired car; its own brain welcomes it back
      send_(esphome::espnow::ESPNOW_BROADCAST_ADDR, reinterpret_cast<uint8_t *>(&m), sizeof(m));
    }
  }

  // For the log / diagnostics
  bool paired() const { return paired_; }
  bool update_mode() const { return update_until_ms_ != 0; }
  bool brain_ok() const { return paired_ && brain_present_(esphome::millis(), 10000); }
  // The board's own small LED: dark while the train runs, steady while it stands, blinking without a brain
  bool board_led(bool blink) const { return brain_ok() ? !train_running_ : blink; }
  uint8_t index() const { return index_; }
  uint8_t train() const { return train_; }
  uint8_t count() const { return count_; }
  uint32_t last_tag() const { return last_tag_; }
  uint32_t tags_read() const { return tags_read_; }
  uint16_t tags_dropped() const { return tags_dropped_; }
  uint16_t send_fails() const { return send_fails_; }
  float lights_ma() const { return lights_ma_; }

 private:
  static constexpr float LAMP_MA = 10.0f;         // one lamp output at 100 % (5 V, 220 ohm, white LED; an estimate)
  static constexpr float PIXEL_CH_MA = 20.0f;     // one WS2812 colour channel at 100 % (typical value, not measured)
  static constexpr float GAMMA = 2.8f;            // ESPHome's default light gamma (the addressable strip uses it)
  static constexpr uint8_t HOME_CHANNEL = 11;     // = espnow: channel in car-common.yaml (the house Wi-Fi channel)

  struct Stored {
    uint8_t brain[6];
  };
  struct Report {
    bool active{false};
    uint16_t seq{0};
    uint32_t tag{0};
    uint32_t seen_us{0};
    uint16_t read_ms{0};
    uint32_t first_ms{0};
    uint32_t last_sent_ms{0};
  };

  static void IRAM_ATTR tir_isr_(void *arg) {
    Car *c = static_cast<Car *>(arg);
    c->tir_rise_us_ = (uint32_t) esp_timer_get_time();
    c->tir_edge_ = true;
  }

  bool brain_present_(uint32_t now, uint32_t window_ms) const {
    return (last_from_brain_ms_ != 0 && now - last_from_brain_ms_ < window_ms) ||
           (last_delivered_ms_ != 0 && now - last_delivered_ms_ < window_ms);
  }

  // Wi-Fi is on only in update mode. While it is on, ESP-NOW follows the Wi-Fi channel (like the brain).
  bool wifi_on_() const {
#ifdef USE_WIFI
    return esphome::wifi::global_wifi_component != nullptr && !esphome::wifi::global_wifi_component->is_disabled();
#else
    return false;
#endif
  }

  void start_update_mode_(uint32_t now) {
#ifdef USE_WIFI
    if (wifi_on_()) return;  // already in update mode (the brain repeats the message)
    update_until_ms_ = now + UPDATE_WINDOW_MS;
    if (update_until_ms_ == 0) update_until_ms_ = 1;
    ESP_LOGW(CAR_TAG, "UPDATE from my brain: Wi-Fi on for %u min, then back to ESP-NOW only",
             (unsigned) (UPDATE_WINDOW_MS / 60000));
    esphome::wifi::global_wifi_component->enable();
#else
    ESP_LOGW(CAR_TAG, "UPDATE asked, but this firmware has no Wi-Fi: update it over USB");
#endif
  }

  // One step of the channel hunt (only while paired). Never while unpaired: pairing happens on channel 11.
  void hunt_step_() {
    if (wifi_on_()) return;  // update mode: ESP-NOW follows the Wi-Fi channel
    static const uint8_t HUNT[] = {11, 1, 6};
    uint8_t ch = HUNT[hunt_pos_ % 3];
    hunt_pos_ = (hunt_pos_ + 1) % 3;
    hunting_ = true;
    ESP_LOGW(CAR_TAG, "No word from the brain for 30 s: trying channel %u", ch);
    set_channel_(ch);
  }
  void set_channel_(uint8_t ch) {
    if (wifi_on_()) return;  // ESPHome marks ESP-NOW as FAILED if the channel is set while Wi-Fi is on
    if (ch == channel_) return;
    esphome::espnow::global_esp_now->set_wifi_channel(ch);
    esphome::espnow::global_esp_now->apply_wifi_channel();
    channel_ = ch;
  }

  void forget_brain_() {
    hunt_pos_ = 0;
    hunting_ = false;
    set_channel_(HOME_CHANNEL);  // an unpaired car always waits on the home channel (pairing happens there)
    if (paired_) esphome::espnow::global_esp_now->del_peer(brain_);
    paired_ = false;
    peer_ok_ = false;
    memset(brain_, 0, 6);
    Stored s{};
    pref_.save(&s);
    esphome::global_preferences->sync();
    last_from_brain_ms_ = 0;
    last_delivered_ms_ = 0;
    for (auto &r : reports_) r.active = false;
    next_beat_ms_ = esphome::millis() + 200;
  }

  void send_(const uint8_t *to, const uint8_t *data, size_t len) {
    bool unicast = memcmp(to, esphome::espnow::ESPNOW_BROADCAST_ADDR, 6) != 0;
    esp_err_t err = esphome::espnow::global_esp_now->send(to, data, len, [this, unicast](esp_err_t status) {
      if (!unicast) return;
      if (status == ESP_OK) {
        last_delivered_ms_ = esphome::millis();
      } else {
        send_fails_++;
      }
    });
    if (err != ESP_OK) send_fails_++;
  }

  // The car's 5 V budget. Lamps first (scaled down only if they alone exceed the budget), then whatever is
  // left goes to the strip. Only one strip type is wired per car, so each gets the whole remainder.
  void apply_lights_(const Lights &l) {
    lights_applied_ = true;
    bool no_pwm = l.no_pwm != 0;  // a reader car (front / last): lamps and plain strip fully on or off only
    float lamp_ma = 0;
    for (int i = 0; i < 16; i++)
      if (lamps_fitted_ & (1u << i)) lamp_ma += l.lamp[i] / 255.0f * LAMP_MA;  // fitted outputs only
    float k = (lamp_ma > budget_ma_ && lamp_ma > 0) ? budget_ma_ / lamp_ma : 1.0f;
    if (no_pwm) {
      // no dimming: if the lamps alone pass the budget, light whole lamps in channel order until it is used up
      float used = 0;
      for (int i = 0; i < 16; i++) {
        bool fitted = lamps_fitted_ & (1u << i);
        bool on = l.lamp[i] >= 128 && (!fitted || used + LAMP_MA <= budget_ma_);  // an empty output draws nothing
        if (on && fitted) used += LAMP_MA;
        if (lamps_[i] != nullptr) lamps_[i]->set_level(on ? 1.0f : 0.0f);
      }
      lamp_ma = used;
    } else {
      lamp_ma *= k;
      for (int i = 0; i < 16; i++)
        if (lamps_[i] != nullptr) lamps_[i]->set_level(l.lamp[i] / 255.0f * k);
    }
    float avail = std::max(0.0f, budget_ma_ - lamp_ma);
    // plain strip: the LEDC duty is the current fraction
    float duty = l.strip_on ? powf(l.strip_level / 255.0f, GAMMA) : 0.0f;
    if (no_pwm) {
      // No 23 kHz switching near a tag reader. The dimming cap (set_plain_max) does not apply here:
      // the strip is fully on, only if the budget has room for all of it (strip_full_ma), else off.
      bool want = l.strip_on && l.strip_level >= 128;
      bool fits = strip_full_ma_ <= 0 || avail >= strip_full_ma_;
      if (want && !fits)
        ESP_LOGW(CAR_TAG, "Reader car: plain strip left OFF (%.0f mA would pass the %.0f mA budget)", strip_full_ma_,
                 budget_ma_);
      duty = want && fits ? 1.0f : 0.0f;
    } else {
      duty = std::min(duty, plain_max_duty_);
      if (strip_full_ma_ > 0) duty = std::min(duty, avail / strip_full_ma_);
    }
    if (plain_ != nullptr) plain_->set_level(duty);
    float plain_ma = duty * strip_full_ma_;
    // addressable strip: pixels x 20 mA x sum over R, G, B of (brightness x channel)^gamma
    float addr_ma = 0;
    if (strip_ != nullptr) {
      auto call = strip_->make_call();
      call.set_transition_length(0);
      uint8_t mx = std::max(l.rgb[0], std::max(l.rgb[1], l.rgb[2]));
      if (l.strip_on && mx > 0) {
        float br = mx / 255.0f;
        float c[3] = {l.rgb[0] / (float) mx, l.rgb[1] / (float) mx, l.rgb[2] / (float) mx};
        auto current = [&](float b) {
          float s = 0;
          for (float x : c) s += powf(b * x, GAMMA);
          return num_leds_ * PIXEL_CH_MA * s;
        };
        float i_full = current(br);
        if (i_full > avail && i_full > 0) br *= powf(avail / i_full, 1.0f / GAMMA);
        addr_ma = current(br);
        call.set_state(br > 0.004f);
        call.set_brightness(br);
        call.set_rgb(c[0], c[1], c[2]);
      } else {
        call.set_state(false);  // addressable strip: off = black (GND is never switched)
      }
      call.perform();
    }
    lights_ma_ = lamp_ma + std::max(plain_ma, addr_ma);
    lights_ver_ = l.ver;
    ESP_LOGD(CAR_TAG, "Lights v%u applied (about %.0f mA of %.0f)", (unsigned) l.ver, lights_ma_, budget_ma_);
  }

  std::array<esphome::output::FloatOutput *, 16> lamps_{};
  esphome::output::FloatOutput *plain_{nullptr};
  esphome::light::LightState *strip_{nullptr};
  esphome::ESPPreferenceObject pref_;
  static constexpr uint32_t UPDATE_WINDOW_MS = 10 * 60 * 1000UL;  // update mode ends by itself after this
  uint32_t update_until_ms_{0};
  int num_leds_{60};
  uint16_t lamps_fitted_{0xFFFF};
  float plain_max_duty_{0.70f};
  float budget_ma_{450}, strip_full_ma_{390};
  gpio_num_t tir_gpio_{GPIO_NUM_19}, boot_gpio_{GPIO_NUM_9};

  bool bound_{false};
  bool paired_{false}, peer_ok_{false};
  uint8_t brain_[6]{};
  uint8_t train_{0}, index_{0}, count_{0};
  uint16_t boot_id_{1};
  uint32_t last_from_brain_ms_{0};
  uint32_t last_delivered_ms_{0};
  uint32_t next_beat_ms_{0}, last_beat_ms_{0};
  uint8_t channel_{HOME_CHANNEL}, hunt_pos_{0};
  bool hunting_{false};
  uint32_t quiet_until_ms_{0}, quiet_from_ms_{0};
  uint32_t boot_down_ms_{0};
  bool boot_done_{false};
  bool lights_applied_{false}, lamps_cleared_{false};
  float lights_ma_{0};
  uint16_t beat_seq_{0};
  uint16_t tag_seq_{0};
  uint16_t send_fails_{0};
  uint16_t tags_dropped_{0};
  uint16_t lights_ver_{0};
  bool train_running_{false};  // the brain says Run is on
  uint16_t carline_mv_{0};
  uint32_t tags_read_{0};
  volatile uint32_t tir_rise_us_{0};
  volatile bool tir_edge_{false};
  uint32_t last_tag_{0};
  uint32_t last_tag_ms_{0};
  std::array<Report, 8> reports_{};
  SendLimiter limiter_;
};

}  // namespace train
