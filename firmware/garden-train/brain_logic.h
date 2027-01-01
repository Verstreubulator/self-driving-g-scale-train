// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// ============================================
// GARDEN TRAIN: the Main board's logic (the "brain"). It runs on a XIAO ESP32-S3 in the battery car.
// ============================================
// STATUS, 31 Dec 2026: runs on my real train. One train, one indoor test track, about 5,800 laps in a week.
//
// What it does:
//   - drives the motor through a Pololu G2 driver (PWM = speed, DIR = direction, SLP = driver on/off). Speed changes
//     are ramps; power is cut at once only in a real emergency;
//   - DEAD-MAN: a separate timer checks every 50 ms that the control loop still runs. After 200 ms without it, the
//     timer switches the motor driver off itself, so a hung program can never leave the motor running;
//   - stops the train by itself, without help from Home Assistant, when:
//       the stop button is pressed, the stop magnet is passed, the motor driver reports a fault, the motor takes too
//       much current or stalls, the train has probably derailed, Home Assistant is lost, a car goes silent for 6 s (did the train split?), the leading
//       tag reader is silent too long (optional), the battery is low for 10 s or too hot, a battery sensor is missing,
//       or the motor supply drops below the battery (main switch turned off?).
//     Every one of these stays in force until a person presses "Resume";
//   - never starts while it is on the charger, and turns Run off, so it can't drive away when the charger is unplugged;
//   - keeps the battery current under a limit: it dims the car lights first, then holds back the motor;
//   - stops at a chosen track tag, once;
//   - pairs the cars one at a time (front, next, last), remembers them, and never takes a car of another train;
//   - sends every car its light settings, and sends them again when a car reports old ones.
//
// WORDS USED BELOW
//   pack           the train's battery
//   Q1             the transistor that switches the train's power (worked by the main switch)
//   INA260 #1/#2   voltage and current sensors: #1 = battery, #2 = motor supply
//   roster         the list of paired cars, front to last
//   latch          a stop that stays in force until "Resume"
//   duty           motor power, 0 to 100 %
//   reader car     the front and the last car: they carry the track tag readers
#pragma once

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "esphome/components/espnow/espnow_component.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/output/binary_output.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text/text.h"
#include "esphome/components/i2c/i2c_bus.h"
#include "esphome/components/api/api_server.h"
#include "train_proto.h"
#include "charger_watch.h"
#include "station_stop.h"
#include "demo_run.h"
#include "derail_watch.h"
#include "cruise.h"
#include "adaptive_cruise.h"
#include "speed_hold.h"

#include <esp_attr.h>
#include <esp_now.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <string>

namespace train {

static const char *const BRAIN_TAG = "brain";

// Reported to Home Assistant as "Stop code"; 0 = no safety stop. 1-19 slow the train down, 20 and up cut the motor at once.
// A fast slow-down can uncouple cars, so only the magnet, a stall, a probable derailment and a firmware update use the QUICK ramp;
// those marked N use the NORMAL ramp (20 % per second: something is wrong). Run off, a lower throttle or a stop at a tag uses
// the "Deceleration" setting instead.
enum StopCode : uint8_t {
  STOP_NONE = 0,
  STOP_BUTTON = 1,           // was "Stop now" (removed 26 Dec 2026: normal stops are gentle)
  STOP_MAGNET = 2,           // stop magnet under D10 (QUICK)
  STOP_HA_LOST = 3,          // N: no API connection, or no heartbeat call for 5 s
  STOP_CAR_SILENT = 4,       // N: a car silent 6 s (train split?)
  STOP_READER_SILENT = 5,    // N: the leading reader read no tag for "Front reader timeout"
  STOP_PACK_LOW = 6,         // N: pack under pack_low_v for 10 s
  STOP_PACK_HOT = 7,         // N: pack over pack_hot_c
  STOP_SENSOR_MISSING = 8,   // N: INA260 #1, INA260 #2 or DS18B20 not answering
  STOP_MOTOR_STALL = 9,      // motor current (estimated) over motor_stall_a for 3 s (QUICK: jammed or derailed)
  STOP_UPDATE = 10,          // firmware update started (QUICK; the upload stalls the loop, the dead-man acts)
  STOP_ALERT_NOT_ARMED = 11, // N: INA260 #2 over-current alert could not be (re)armed
  STOP_LAP_SLOW = 12,        // too slow between the cards: derailed? (QUICK; N when only the demo's own lap check runs)
  STOP_NO_CARD = 13,         // no card for much longer than normal: derailed? (QUICK; N as above)
  STOP_DEADMAN = 20,         // control loop stalled (HARD)
  STOP_FLT = 21,             // G2 driver fault (HARD)
  STOP_OVERCURRENT = 22,     // INA260 #2 over-current alert (HARD)
  STOP_SUPPLY_SAG = 23,      // motor supply more than 2 V below the pack while driving: Q1 is turning off (HARD)
  STOP_EMERGENCY = 24,       // Emergency stop button (HARD; also turns Run off)
};

enum PairMode : uint8_t { PAIR_NONE = 0, PAIR_FRONT, PAIR_NEXT, PAIR_LAST };

class Brain {
 public:
  using TagCallback = std::function<void(int car, const char *reader, uint32_t tag, uint32_t seq, uint32_t age_ms)>;

  static Brain &get() {
    static Brain b;
    return b;
  }

  // ---- wiring (on_boot priority -200: after ESPHome's own setup, ESP-NOW included) ----
  void bind(uint8_t train_no, esphome::output::FloatOutput *pwm, esphome::output::BinaryOutput *dir,
            esphome::output::BinaryOutput *slp, gpio_num_t slp_gpio, gpio_num_t flt_gpio, gpio_num_t magnet_gpio,
            esphome::i2c::I2CBus *bus, esphome::switch_::Switch *run_sw, esphome::text::Text *stop_text,
            esphome::text_sensor::TextSensor *reason, esphome::text_sensor::TextSensor *front_tag,
            esphome::text_sensor::TextSensor *rear_tag) {
    train_ = train_no;
    pwm_ = pwm;
    dir_ = dir;
    slp_ = slp;
    slp_gpio_ = slp_gpio;
    flt_gpio_ = flt_gpio;
    magnet_gpio_ = magnet_gpio;
    bus_ = bus;
    run_sw_ = run_sw;
    stop_text_ = stop_text;
    reason_ts_ = reason;
    front_ts_ = front_tag;
    rear_ts_ = rear_tag;
  }
  void set_tag_callback(TagCallback cb) { tag_cb_ = std::move(cb); }

  // Odometer: real feet between the cards, forward and in reverse, and the hours with the motor on. Kept in flash, saved whenever the train stands (a power cut
  // while driving loses only that drive). start_ft counts for a new board, or when the train file gets another start value.
  void set_odometer(float start_ft, float start_hours) {
    odo_pref_ = esphome::global_preferences->make_preference<Odo>(0x47544F45UL /* "GTOE": feet and hours */);
    Odo o{};
    if (!odo_pref_.load(&o) || o.start != start_ft || o.start_h != start_hours || !(o.ft >= 0) || !(o.sec >= 0))
      o = Odo{start_ft, start_hours, start_ft, start_hours * 3600.0};
    odo_ = o;
    odo_saved_ = -1;
  }
  float odometer_miles() const { return odo_.ft / 5280.0; }
  float driving_hours() const { return odo_.sec / 3600.0; }

  // Every motor reading (8 a second) as text, 8 at a time, for tests: "ms,supply V,supply A,motor V,ft/s;..."
  void set_motor_log(bool on) { motor_log_ = on, motor_txt_.clear(), motor_n_ = 0; }
  void set_motor_log_callback(std::function<void(std::string)> cb) { motor_cb_ = std::move(cb); }

  void setup() {
    pref_ = esphome::global_preferences->make_preference<Roster>(0x47544253UL /* "GTBS": roster with the last-car mark */);
    Roster r{};
    if (pref_.load(&r) && r.count <= MAX_CARS) roster_ = r;
    // The roster cars are added to ESP-NOW (the radio) in tick(): it starts late and refuses add_peer() before that.
    peers_ok_ = false;
    lights_ver_ = 1 + esphome::random_uint32() % 60000;  // a restarted brain never re-uses a car's last version
    loco_ver_ = 1 + esphome::random_uint32() % 60000;    // the same for the loco's headlight
    ESP_LOGI(BRAIN_TAG, "Train %u: %u car(s) in the roster%s", train_, roster_.count, roster_.has_last ? "" : " (no last car)");
    pwm_->set_level(0);
    slp_->turn_off();
    awake_ = false;

    // The driver fault (D7) and the stop magnet (D10) use interrupts, so even a pulse shorter than one loop pass is
    // caught. The board has the pull-up resistors (R6, R19). The display sensors read the level in YAML.
    gpio_config_t io{};
    io.pin_bit_mask = (1ULL << flt_gpio_) | (1ULL << magnet_gpio_);
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_NEGEDGE;
    gpio_config(&io);
    esp_err_t e = gpio_install_isr_service(0);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) ESP_LOGE(BRAIN_TAG, "GPIO interrupt service failed (%d)", e);
    gpio_isr_handler_add(flt_gpio_, &Brain::flt_isr_, this);
    gpio_isr_handler_add(magnet_gpio_, &Brain::magnet_isr_, this);

    // INA260 #2 (address 0x41) raises ALERT on over-current. Checked every 10 s and set again if the chip has reset.
    alert_ok_ = arm_alert_();
    ESP_LOGI(BRAIN_TAG, "INA260 #2 over-current alert at %.2f A: %s", motor_alert_a_, alert_ok_ ? "set" : "FAILED");

    // A restart stays visible in Status until Run is turned on or Resume is pressed.
    boot_note_ = std::string("stopped (restarted: ") + reset_reason_() + ")";
    boot_note_active_ = true;
    publish_reason_(boot_note_);

    last_tick_us_.store((uint32_t) esp_timer_get_time(), std::memory_order_relaxed);
    esp_timer_create_args_t args{};
    args.callback = &Brain::deadman_cb_;
    args.arg = this;
    args.name = "deadman";
    if (esp_timer_create(&args, &deadman_timer_) == ESP_OK) esp_timer_start_periodic(deadman_timer_, 50000);
    bound_ = true;
  }

  // ---- settings from Home Assistant ----
  // Run pressed during a safety stop is refused: the control loop turns the switch back OFF, so a later Resume never
  // starts the train by itself. First Resume, then Run. A stop that finds Run already on leaves it on, so the motor keeps
  // braking on a slope; Resume then turns it off (it only unlocks, it never starts the train).
  void set_run(bool on) {
    if (on && latched_) {
      run_ = false;
      run_refused_ = true;
      return;
    }
    run_ = on;
    if (on) {
      hold_ = false;  // Run off -> on also releases a stop-at-tag hold
      boot_note_active_ = false;
      station_note_ = nullptr;
    } else {
      station_.cancel();  // Run off also cancels a stop at the charging point, and a demo
      demo_.cancel();
    }
  }
  // Stop at the charging point or the maintenance point (station_stop.h). Forward only: the cards come in the other order in reverse.
  void set_station_cards(StationStop::Place p, const std::string &stop, const std::string &slow, const std::string &early) {
    station_.set_stop_card((uint32_t) strtoul(stop.c_str(), nullptr, 10), p);
    station_.set_slow_card((uint32_t) strtoul(slow.c_str(), nullptr, 10), p);
    station_.set_early_card((uint32_t) strtoul(early.c_str(), nullptr, 10), p);
    if (p == StationStop::CHARGING) demo_.set_point_card(station_.stop_card(p));  // the demo ends at the charging point
  }
  // Lowest speed for normal running (slower than about 8 V the #25 locomotive climbs off the rails at the
  // end of a curve). A lower Throttle or demo speed runs at this one; 0 still means stand. Only the ramps, the slow last
  // feet to a stop, reverse and the battery's own limit go below it. Cruise control may lower the voltage more: downhill. 0 = no lowest speed.
  void set_min_run(float pct) { min_run_ = clamp_(pct, 0, 80); }
  void set_crawl(float pct) { station_.set_crawl(clamp_(pct, 22, 50)); }
  // "Stop at charging point" / "Stop at maintenance point". Running forward: finish the lap and stop there. Standing: drive there. In reverse: it only
  // stops (the yaml turns Run off); the train never changes direction by itself.
  // Speed = Throttle, but at least the crawl speed. Returns true when the yaml must turn Run on.
  bool station_go(StationStop::Place p) {
    station_note_ = nullptr;
    if (latched_ || !station_.ready(p)) {
      ESP_LOGW(BRAIN_TAG, "Stop at the %s point refused: a safety stop is on, or a card number is missing", place_name_(p));
      return false;
    }
    // A card number that is not on this track (left over from another one) would never be read: the train would drive on for ever
    if (derail_.ready() && (derail_.place(station_.stop_card(p)) < 0 || derail_.place(station_.slow_card(p)) < 0)) {
      station_note_ = "refused: this stop's card numbers are not on this track (Settings)";
      return false;
    }
    if (in_reverse()) {
      station_note_ = "in reverse: set Direction to Forward first";
      return false;
    }
    if (at_point_(p)) {
      station_note_ = p == StationStop::MAINTENANCE ? "already at the maintenance point" : "already at the charging point";
      return false;
    }
    release_hold();  // Run may still be on: without this, a train held at a tag would stay there
    station_.arm(p);
    ESP_LOGI(BRAIN_TAG, "The train will stop at the %s point", place_name_(p));
    return true;
  }
  // The demo (demo_run.h): its own laps and speeds, then the stop at the charging point. True = the yaml must turn Run on.
  bool demo_start() {
    station_note_ = nullptr;
    if (latched_ || want_reverse_ || reverse_ || !station_.ready() || !demo_.start(esphome::millis(), at_point_(StationStop::CHARGING))) {
      ESP_LOGW(BRAIN_TAG, "Demo refused: a safety stop is on, the direction is reverse, or a card number is missing");
      if (!latched_) station_note_ = want_reverse_ || reverse_ ? "demo refused: set Direction to Forward first"
                                                               : "demo refused: set the cards and laps first";
      return false;
    }
    release_hold();
    station_.cancel();
    if (demo_.laps() == 1) station_.arm();
    ESP_LOGI(BRAIN_TAG, "Demo: %d laps", demo_.laps());
    return true;
  }
  void demo_cancel() { demo_.cancel(); }
  bool demo_active() const { return demo_.active(); }
  void set_demo_first(float pct, float laps) { demo_.set_first(clamp_(pct, 0, 100), (int) laps); }
  void set_demo_second(float pct, float laps) { demo_.set_second(clamp_(pct, 0, 100), (int) laps); }
  // table_ft = the lap on which these times were measured, lap_ft = this track's (0 = the same). On a new track only the cards and the lap
  // length change; the locomotive's speeds stay right (with a 200 ft lap 50 % would have meant 9.8 ft/s)
  // A typing error in one of these two lists: said in the log and in Status while the train stands, or nobody would know that the derailment
  // stop and the cruise control are off
  void set_lap_times(const std::string &s, float table_ft = 0, float lap_ft = 0) {
    if (demo_.set_laps_table(s, table_ft > 0 && lap_ft > 0 ? lap_ft / table_ft : 1)) return;
    list_note_ = "check lap_times in the train's file: an entry is wrong, or more than 8";
    ESP_LOGE(BRAIN_TAG, "%s", list_note_);
  }
  void set_track(const std::string &cards, float lap_ft) {
    if (derail_.set_track(cards, lap_ft)) return;
    list_note_ = "check track_cards in the train's file: derailment stop and cruise control are OFF";
    ESP_LOGE(BRAIN_TAG, "%s", list_note_);
  }
  void set_derail_stop(bool on) { derail_on_ = on; }
  // Cruise control (cruise.h): holds the normal speed of the setting, whatever the track or the motor does
  void set_cruise(bool on) {
    if (on != cruise_on_) {
      cruise_.forget();
      adaptive_.forget();
      hold_speed_.forget();
    }
    cruise_on_ = on;
  }
  // The curves of the track (adaptive_cruise.h). Without them, or with a typing error in them: cruise.h
  void set_turns(const std::string &turns, float lap_ft, float nose_ft, float wheels_ft, float lead_ft) {
    if (!adaptive_.set_track(turns, lap_ft, nose_ft, wheels_ft, lead_ft) && !turns.empty())
      ESP_LOGE(BRAIN_TAG, "track_turns can't be read: using the simple cruise control");
  }
  // Cruise control by speed (speed_hold.h): the motor's resistance and its volts per ft/s. 0 = the older cruise controls
  void set_motor_model(float ohm, float v_per_fps) { hold_speed_.set_motor(ohm, v_per_fps); }
  void set_motor_warmth(float cold_pct, float usual_w, float tau_s) { hold_speed_.set_warmth(cold_pct, usual_w, tau_s); }
  void set_motor_turns(const std::string &turns, float lap_ft, float ahead_ft) { hold_speed_.set_turns(turns, lap_ft, ahead_ft); }
  void set_turn_slip(float pct) { hold_speed_.set_turn_slip(pct); }
  float motor_heat() const { return hold_speed_.heat(); }
  void set_track_speed(float fps) { track_fps_ = clamp_(fps, 0, 5); }  // wanted speed with cruise control on; 0 = the Throttle's
  // For the moment cruise control or the track speed is switched off: the Throttle that keeps the present speed, or, standing, the
  // speed the train would have had. 0 = leave the Throttle alone. Parked, a Throttle left at 100 % meant full speed at the next Run (1 Jan 2027)
  float throttle_instead() const {
    if (in_reverse() || demo_active()) return 0;
    if (duty_ > 0) return duty_;
    return cruise_on_ && track_fps_ > 0 && derail_ready_() ? at_least_(pct_for_(track_fps_)) : 0;
  }
  float motor_fps() const { return duty_ > 0 ? hold_speed_.fps() : 0; }  // speed now, by the motor
  float motor_scale() const { return hold_speed_.scale(); }
  void set_turn_boost(float pct) { adaptive_.set_boost(pct); }
  void set_motor_max_v(float v) { motor_max_v_ = clamp_(v, 5, 25); }  // the most the motor ever gets, also uphill
  float target_fps() const { return duty_ > 0 ? target_fps_() : 0; }  // the speed this setting stands for
  float cruise_trim() const { return drive_ - duty_; }                // points of the setting added now
  float speed_fps() const { return duty_ > 0 ? derail_.speed_fps() : 0; }  // measured between the last two cards
  float pace_pct() const { return duty_ > 0 && derail_.ratio() > 0 ? derail_.ratio() * 100.0f : NAN; }  // time needed, 100 = normal
  void station_cancel(StationStop::Place p) { if (station_.active(p)) station_.cancel(); }
  bool in_reverse() const { return reverse_ || want_reverse_; }
  bool station_active(StationStop::Place p) const { return station_.active(p); }
  void set_throttle(float pct) { throttle_ = clamp_(pct, 0, 100); }
  void set_full_v(float v) { full_v_ = clamp_(v, 5, 25); }  // motor volts at 100 %
  void set_max(float pct) { max_ = clamp_(pct, 0, 100); }
  void set_accel(float pct_per_s) { accel_ = clamp_(pct_per_s, 1, 100); }
  void set_decel(float pct_per_s) { decel_ = clamp_(pct_per_s, 5, 100); }  // Run off / lower throttle; not the safety stops
  // A direction change while running (or about to run) stops the train and turns Run OFF, so it never drives
  // off the other way by itself. The direction flips once the train stands still.
  void set_reverse(bool rev) {
    if (rev != want_reverse_ && (duty_ > 0.0f || (run_ && speed_() > 0))) {
      ESP_LOGW(BRAIN_TAG, "Direction changed while running: stopping, Run OFF. Turn Run on again to go the new way.");
      if (run_sw_ != nullptr) run_sw_->turn_off(); else run_ = false;
    }
    if (rev != want_reverse_) {
      station_.cancel();
      demo_.cancel();
    }
    want_reverse_ = rev;
  }
  void set_check_cars(bool on) { check_cars_ = on; }
  void set_stop_ha_lost(bool on) { stop_ha_lost_ = on; }
  void set_require_tags(bool on) { require_tags_ = on; }
  void set_tag_timeout(float s) { tag_timeout_ms_ = (uint32_t) (clamp_(s, 1, 120) * 1000); }
  void set_stop_at_tag(const std::string &s) {
    stop_at_tag_ = (uint32_t) strtoul(s.c_str(), nullptr, 10);  // 0 / empty = none
  }
  void set_limits(float pack_low_v, float pack_hot_c, float pack_max_a, float motor_alert_a, float motor_stall_a) {
    pack_low_v_ = pack_low_v;
    pack_hot_c_ = pack_hot_c;
    pack_max_a_ = pack_max_a;
    motor_alert_a_ = motor_alert_a;
    motor_stall_a_ = motor_stall_a;
  }
  void set_charger_min_a(float a) { charger_.set_min_discharge(a); }
  // The train's cars, known by their radio address (MAC), front to last: "AA:BB:CC:DD:EE:FF,..." from the train's yaml.
  // With this list a Pair press takes ONLY the car due at that place, so every car can stay powered while pairing, and
  // "Pair whole train" pairs them all in order. Empty list = the first unpaired car that answers is taken.
  // One bad entry = the whole list is ignored (and the pairing note says so), never a shifted order.
  void set_known_cars(const std::string &list) {
    known_n_ = 0;
    known_bad_ = false;
    size_t i = 0;
    while (i <= list.size()) {
      size_t j = list.find(',', i);
      if (j == std::string::npos) j = list.size();
      std::string item = list.substr(i, j - i);
      i = j + 1;
      if (item.find_first_not_of(" ") == std::string::npos) continue;
      unsigned v[6];
      char extra;
      if (known_n_ >= MAX_CARS ||
          sscanf(item.c_str(), " %x:%x:%x:%x:%x:%x %c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &extra) != 6) {
        ESP_LOGE(BRAIN_TAG, "known_cars: '%s' is not a radio address (or more than 8 cars): car list NOT used", item.c_str());
        known_n_ = 0;
        known_bad_ = true;
        return;
      }
      for (int k = 0; k < 6; k++) known_[known_n_][k] = (uint8_t) v[k];
      known_n_++;
    }
    if (known_n_ > 0) ESP_LOGI(BRAIN_TAG, "Car list: %u cars, front to last", known_n_);
  }
  // The locomotive board (lamps + air sensor), by its radio address, from the train's yaml (loco_mac). It is NOT a car:
  // it never joins the roster (car 1 must stay the front reader car) and its silence never stops the train. It only
  // takes two lamps: channel 0 = headlight, 1 = cab light, each dimmable 0-255, in a MSG_LIGHTS sent when either light
  // changes and again whenever the loco's heartbeat shows an older version. Empty = no loco board. (A lit tender has its
  // own Car board.)
  void set_loco(const std::string &mac) {
    loco_valid_ = false;
    if (mac.find_first_not_of(' ') == std::string::npos) return;
    unsigned v[6];
    char extra;
    if (sscanf(mac.c_str(), " %x:%x:%x:%x:%x:%x %c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &extra) != 6) {
      ESP_LOGE(BRAIN_TAG, "loco_mac: '%s' is not a radio address: no loco board", mac.c_str());
      return;
    }
    for (int k = 0; k < 6; k++) loco_mac_[k] = (uint8_t) v[k];
    loco_valid_ = true;
    loco_due_ = true;
    ESP_LOGI(BRAIN_TAG, "Loco board %s (headlight + cab light)", mac_str(loco_mac_).c_str());
  }
  // From the "Headlight" and "Cab light" lights (0-1, Home Assistant's gamma already applied, like "Car lamps").
  void set_headlight(float level) {
    headlight_ = lamp_level_(level);
    loco_changed_();
  }
  void set_cab_light(float level) {
    cab_light_ = lamp_level_(level);
    loco_changed_();
  }
  // Heard within 6 s (the same rule as a car)
  bool loco_connected() const {
    return loco_valid_ && loco_last_ms_ != 0 && esphome::millis() - loco_last_ms_ < 6000;
  }
  // The loco board's readings (NAN = none, or the loco is silent)
  float loco_air_c() const { return loco_reading_(loco_beat_.air_c10); }
  float loco_air_rh() const { return loco_reading_(loco_beat_.air_rh10); }
  float loco_chip_c() const { return loco_reading_(loco_beat_.chip_c10); }
  // The cars' everyday names, in the same order as the known_cars list, for "Cars connected".
  void set_car_names(const std::string &list) {
    names_n_ = 0;
    size_t i = 0;
    while (i <= list.size() && names_n_ < MAX_CARS) {
      size_t j = list.find(',', i);
      if (j == std::string::npos) j = list.size();
      std::string item = list.substr(i, j - i);
      i = j + 1;
      size_t a = item.find_first_not_of(' ');
      if (a == std::string::npos) continue;
      names_[names_n_++] = item.substr(a, item.find_last_not_of(' ') - a + 1);
    }
  }
  // One press: front, next ..., last, in the list's order. Each step still waits for the car's first heartbeat.
  void pair_whole_train() {
    if (known_bad_) return pair_refuse_("the car list in the brain's yaml has a bad entry: fix it first");
    if (known_n_ == 0) return pair_refuse_("no car list in the brain's yaml: use Pair front / next / last");
    auto_pair_ = true;
    pair(PAIR_FRONT);
    if (pair_mode_ == PAIR_NONE) auto_pair_ = false;  // refused
  }

  // ---- inputs ----
  void set_overcurrent(bool oc) { overcurrent_ = oc; }   // INA260 #2 ALERT (level, 300 ms filter in YAML)
  void set_pack_v(float v) {                             // INA260 #1 bus voltage, every 1 s
    if (std::isnan(v) || v < 1.0f) return;
    uint32_t now = esphome::millis();
    pack_v_ = v;
    last_pack_v_ms_ = now;
    if (v >= pack_low_v_) pack_low_since_ms_ = 0;
    else if (pack_low_since_ms_ == 0) pack_low_since_ms_ = now;
  }
  // Total battery current (INA260 #1, every 1 s). Over pack_max_a for 2 s: dim the car lights a step; once they
  // are off, hold back the motor a step. Under 85 % of the limit: give the motor back first, then the lights.
  void set_pack_i(float a) {
    if (std::isnan(a)) return;
    pack_i_ = a;
    bool was_on_charger = charger_.on_charger();
    charger_.reading(a, duty_ > 0.0f, esphome::millis());
    if (charger_.on_charger() != was_on_charger)
      ESP_LOGI(BRAIN_TAG, "Charger: %s (pack current %.3f A)", was_on_charger ? "gone" : "connected", a);
    if (a > pack_max_a_) {
      if (++over_n_ >= 2) {
        if (lights_on_() && lights_scale_ > 0.0f) {
          lights_scale_ = std::max(0.0f, lights_scale_ - 0.25f);
          bump_lights_();
          ESP_LOGW(BRAIN_TAG, "Pack current %.2f A over %.1f A: car lights to %.0f %%", a, pack_max_a_, lights_scale_ * 100);
        } else {
          motor_cap_ = std::max(10.0f, std::min(motor_cap_, duty_) - 5.0f);
          ESP_LOGW(BRAIN_TAG, "Pack current %.2f A over %.1f A: motor capped at %.0f %%", a, pack_max_a_, motor_cap_);
        }
      }
    } else {
      over_n_ = 0;
      if (a < 0.85f * pack_max_a_) {
        if (motor_cap_ < 100.0f) {
          motor_cap_ = std::min(100.0f, motor_cap_ + 2.0f);
        } else if (lights_scale_ < 1.0f) {
          lights_scale_ = std::min(1.0f, lights_scale_ + 0.1f);
          bump_lights_();
        }
      }
    }
  }
  // Motor stall: INA260 #2 measures the driver's SUPPLY current, which is roughly duty x motor current (an estimate).
  // Above 20 % duty, supply / duty over motor_stall_a for 3 s without a break = stalled or jammed.
  // motor_stall_a must be WELL below the limit of the motor driver (about 3.6 A): while the driver limits the current it switches
  // off early, so the real duty is lower than the one asked for and this estimate reads too low (a jammed #25: about 2.5 A).
  void set_motor_i(float a) {
    if (std::isnan(a)) return;
    motor_supply_i_ = a;
    uint32_t now = esphome::millis();
    motor_i_ms_ = now;
    if (duty_ > 0.0f && !reverse_ && motor_v_ms_ != 0 && now - motor_v_ms_ < 1000)
      hold_speed_.on_motor(now, motor_v_, a, motor_v_ * std::min(1.0f, drive_ / 100.0f * scale_), target_fps_(), holding_);
    if (motor_log_ && duty_ > 0.0f && motor_cb_) {
      char b[64];
      snprintf(b, sizeof(b), "%u,%.2f,%.4f,%.3f,%.3f;", (unsigned) now, motor_v_, a, motor_v_ * std::min(1.0f, drive_ / 100.0f * scale_), hold_speed_.fps());
      motor_txt_ += b;
      if (++motor_n_ >= 8) motor_cb_(motor_txt_), motor_txt_.clear(), motor_n_ = 0;
    }
    if (motor_stall_a_ > 0 && duty_ >= 20.0f && a / (drive_ / 100.0f * scale_) > motor_stall_a_) {
      if (stall_since_ms_ == 0) stall_since_ms_ = now;
      else if (now - stall_since_ms_ >= 3000)
        latch_("motor stalled or jammed (high current at low speed)", QUICK, STOP_MOTOR_STALL);
    } else {
      stall_since_ms_ = 0;
    }
  }
  // Motor supply voltage (INA260 #2, after Q1), every 125 ms. Two dangers:
  //  - over REGEN_HOLD_V while slowing down: the motor works as a generator and pumps energy back. Hold the duty (stop
  //    braking harder) until the voltage falls, for at most 3 s at a time; then the ramp goes on;
  //  - more than 2 V below the pack with the motor on, four readings in a row (0.5 s): Q1 is turning off (main switch?).
  //    Motor off at once: braking with no battery behind it would pump the supply voltage up.
  void set_motor_v(float v) {
    if (std::isnan(v)) return;
    uint32_t now = esphome::millis();
    motor_v_ = v;
    motor_v_ms_ = now;
    bool pack_fresh = last_pack_v_ms_ != 0 && now - last_pack_v_ms_ < 2000;
    if (duty_ > 0.0f && pack_fresh && v < pack_v_ - SAG_MARGIN_V) {
      if (++sag_n_ >= 4) {
        char b[80];
        snprintf(b, sizeof(b), "motor supply %.1f V, pack %.1f V: main switch off? (motor off)", v, pack_v_);
        duty_ = 0;
        latch_(b, HARD, STOP_SUPPLY_SAG);
      }
    } else {
      sag_n_ = 0;
    }
  }
  void set_pack_temp(float c) {
    pack_c_ = c;
    if (!std::isnan(c)) last_pack_c_ms_ = esphome::millis();
  }
  // Home Assistant calls the API action "ha_heartbeat" every 2 s.
  void ha_heartbeat() {
    last_hb_ms_ = esphome::millis();
    hb_count_++;
  }

  // ---- buttons ----
  void stop_now(const char *why, uint8_t code = STOP_BUTTON) { latch_(why, QUICK, code); }
  // Motor power off at once (the train coasts). Run goes OFF too, so Resume alone never starts the train again.
  void emergency_stop() {
    latch_("EMERGENCY STOP pressed", HARD, STOP_EMERGENCY);
    if (run_sw_ != nullptr) run_sw_->turn_off();
    run_ = false;
  }
  void resume() {
    if ((fault_ && awake_) || overcurrent_) {
      ESP_LOGW(BRAIN_TAG, "Resume refused: driver fault or over-current still present");
      return;
    }
    station_note_ = nullptr;
    if ((latched_ || hold_) && run_) {  // only unlocks: Run must be pressed again
      if (run_sw_ != nullptr) run_sw_->turn_off();
      run_ = false;
    }
    if (latched_hard_) sleep_driver_();  // a G2 fault clears when it sleeps; it wakes on the next ramp
    if (stop_code_ == STOP_LAP_SLOW) hold_speed_.forget_pull();
    latched_ = false;
    latched_hard_ = false;
    hold_ = false;
    stop_code_ = STOP_NONE;
    boot_note_active_ = false;
    uint32_t now = esphome::millis();
    started_moving_ms_ = now;
    if (pack_low_since_ms_ != 0) pack_low_since_ms_ = now;  // a low pack stops it again after another 10 s
    stall_since_ms_ = 0;
    sag_n_ = 0;
    regen_hold_ms_ = 0;
    publish_reason_(run_ ? "running" : "stopped (Run is off)");
  }
  // Releases ONLY a stop-at-tag hold (a safety stop stays in force).
  void release_hold() {
    if (!hold_) return;
    hold_ = false;
    ESP_LOGI(BRAIN_TAG, "Hold released");
  }
  // Pairing, one car per press. Front = car 1 (front reader), next = the following cars in order, last = the
  // last car (rear reader, end lights). Each press accepts exactly ONE unpaired car, for 60 s.
  void pair(PairMode m) {
    const char *what = m == PAIR_FRONT ? "front" : (m == PAIR_LAST ? "last" : "next");
    if (run_ || duty_ > 0) return pair_refuse_("turn Run off first");
    if (m == PAIR_FRONT && roster_.count != 0) return pair_refuse_("press Forget all cars first");
    if (m != PAIR_FRONT && roster_.count == 0) return pair_refuse_("pair the front car first");
    if (m != PAIR_FRONT && roster_.has_last) return pair_refuse_("the last car is already paired");
    if (roster_.count >= MAX_CARS) return pair_refuse_("the roster is full (8 cars)");
    if (pending_.valid) return pair_refuse_("a car is still answering the last press: wait a few seconds");
    if (known_n_ > 0 && m == PAIR_NEXT && roster_.count + 1 >= known_n_)
      return pair_refuse_("the next car on the list is the last one: press Pair last car");
    if (known_n_ > 0 && m != PAIR_FRONT && roster_.count >= known_n_)
      return pair_refuse_("every car on the list is paired");
    pair_mode_ = m;
    pair_until_ms_ = esphome::millis() + 60000;
    pair_note_ = std::string("waiting for the ") + what + " car";
    if (known_n_ > 0) {
      pair_note_ += " (" + mac_str(expected_car_()) + ")";
      ESP_LOGI(BRAIN_TAG, "PAIRING the %s car for 60 s: only %s is taken", what, mac_str(expected_car_()).c_str());
    } else {
      ESP_LOGI(BRAIN_TAG, "PAIRING the %s car for 60 s: power up exactly ONE unpaired car", what);
    }
  }
  // The cars run without Wi-Fi; this tells ONE car (place 1 = front) to turn its Wi-Fi on for an update.
  // The car comes back with Wi-Fi off after the update, or after 10 minutes without one.
  void update_car(int place) {
    if (run_ || duty_ > 0) {
      pair_note_ = "Update refused: turn Run off first";
      return;
    }
    if (place < 1 || place > roster_.count) {
      pair_note_ = "Update refused: no car " + std::to_string(place) + " (" + std::to_string(roster_.count) + " paired)";
      return;
    }
    if (!heard_(place - 1)) {
      pair_note_ = "Update refused: car " + std::to_string(place) + " does not answer";
      return;
    }
    const uint8_t *mac = roster_.mac[place - 1];
    Update m{};
    fill_header(m.h, MSG_UPDATE);
    send_(mac, reinterpret_cast<uint8_t *>(&m), sizeof(m), true);
    pair_note_ = "car " + std::to_string(place) + " (" + mac_str(mac) + ") told to turn Wi-Fi on for 10 min";
    update_note_ms_ = esphome::millis();
    ESP_LOGI(BRAIN_TAG, "UPDATE: car %d %s told to turn its Wi-Fi on", place, mac_str(mac).c_str());
  }
  // The same for the locomotive board, which is not in the roster.
  void update_loco() {
    if (run_ || duty_ > 0) {
      pair_note_ = "Update refused: turn Run off first";
      return;
    }
    if (!loco_connected()) {
      pair_note_ = "Update refused: the loco board does not answer";
      return;
    }
    Update m{};
    fill_header(m.h, MSG_UPDATE);
    send_(loco_mac_, reinterpret_cast<uint8_t *>(&m), sizeof(m), true);
    pair_note_ = "loco board told to turn Wi-Fi on for 10 min";
    update_note_ms_ = esphome::millis();
    ESP_LOGI(BRAIN_TAG, "UPDATE: loco board told to turn its Wi-Fi on");
  }
  void forget_cars() {
    if (run_ || duty_ > 0) {
      pair_note_ = "Forget refused: turn Run off first";
      return;
    }
    // Tell every car to forget this brain (so it can join another train), then drop the peers a second later.
    for (uint8_t i = 0; i < roster_.count; i++) {
      Release m{};
      fill_header(m.h, MSG_RELEASE);
      send_(roster_.mac[i], reinterpret_cast<uint8_t *>(&m), sizeof(m), true);
    }
    pending_del_ = roster_;
    if (pending_.valid && pending_del_.count < MAX_CARS) memcpy(pending_del_.mac[pending_del_.count++], pending_.mac, 6);
    pending_ = Pending{};
    del_at_ms_ = esphome::millis() + 1000;
    roster_ = Roster{};
    cars_ = {};
    pref_.save(&roster_);
    sync_due_ = true;
    pair_mode_ = PAIR_NONE;
    auto_pair_ = false;
    pair_note_ = "roster cleared";
    ESP_LOGI(BRAIN_TAG, "Roster cleared; the cars were told to forget this brain");
  }

  // ---- lights (from the HA light entities) ----
  // Never dark above 0: the 2.8 curve made 5 and 10 % of a slider less than 1 of 255 (1 Jan 2027)
  static uint8_t lamp_level_(float v) { return v <= 0 ? 0 : (uint8_t) std::max(1L, lroundf(clamp_(v, 0, 1) * 255)); }
  void set_lamps(float level) { lamps_ = lamp_level_(level); bump_lights_(); }
  void set_end_lights(bool on) { end_lights_ = on; bump_lights_(); }
  // The end lights' brightness, 0-1 on the same scale as a Home Assistant slider (the 2.8 curve is applied here)
  void set_end_level(float level) {
    end_level_ = lamp_level_(powf(clamp_(level, 0, 1), 2.8f));
    bump_lights_();
  }
  // On: the reader cars dim like the others. Off: only fully on or off, in case dimming disturbs the tag readers.
  void set_dim_readers(bool on) { dim_readers_ = on; bump_lights_(); }
  void set_strip(int ch, float v) { rgb_[ch] = (uint8_t) (clamp_(v, 0, 1) * 255); bump_lights_(); }

  // ---- radio ----
  bool on_frame(const uint8_t *src, const uint8_t *data, uint16_t size) {
    uint8_t type = check_frame(data, size);
    if (type == 0) return false;
    uint32_t now = esphome::millis();
    if (loco_valid_ && memcmp(src, loco_mac_, 6) == 0) {  // the locomotive board: lamps only, never a car
      loco_last_ms_ = now;
      if (type == MSG_HEARTBEAT && reinterpret_cast<const Heartbeat *>(data)->lights_ver != loco_ver_) loco_due_ = true;
      if (type == MSG_HEARTBEAT && size >= sizeof(LocoBeat)) memcpy(&loco_beat_, data, sizeof(LocoBeat));
      return true;
    }
    int idx = find_car_(src);
    if (idx >= 0 && !esp_now_is_peer_exist(src)) esphome::espnow::global_esp_now->add_peer(src);  // belt and braces
    if (type == MSG_HELLO) {
      const Hello *h = reinterpret_cast<const Hello *>(data);
      if (idx >= 0) {  // one of ours: it restarted, or lost us for a minute
        cars_[idx].new_boot(h->boot_id);
        send_welcome_(idx);
        return true;
      }
      bool is_pending = pending_.valid && memcmp(pending_.mac, src, 6) == 0;
      if (is_pending) {  // our WELCOME was lost: send it again
        send_welcome_to_(src, roster_.count, roster_.count + 1);
        return true;
      }
      if (pair_mode_ == PAIR_NONE || (int32_t) (pair_until_ms_ - now) <= 0) return true;  // not pairing
      if (known_n_ > 0 && memcmp(expected_car_(), src, 6) != 0) return true;  // car list: not the car due now
      if (h->paired) {
        ESP_LOGW(BRAIN_TAG, "Car %s belongs to another brain: NOT taken", mac_str(src).c_str());
        pair_note_ = "a car of another train answered and was NOT taken (Forget all cars on its own train first)";
        return true;
      }
      if (pending_.valid) {  // a second unpaired car while one is being welcomed: one car per press
        ESP_LOGW(BRAIN_TAG, "A second unpaired car %s answered: ignored (one car per Pair press)", mac_str(src).c_str());
        return true;
      }
      // The car joins the roster only when it answers the WELCOME with a heartbeat (below), so a lost WELCOME never
      // leaves a car in the roster that does not know it is paired.
      pending_.valid = true;
      memcpy(pending_.mac, src, 6);
      pending_.boot_id = h->boot_id;
      pending_.mode = pair_mode_;
      // 15 s to answer, even past the end of the window: a lost WELCOME is resent at the car's next HELLO (every
      // 10 s once a car has been up 20 s)
      pending_.until_ms = now + 15000;
      pair_note_ = "car answered, waiting for its first heartbeat";
      ESP_LOGI(BRAIN_TAG, "Pairing: WELCOME to %s, waiting for its heartbeat", mac_str(src).c_str());
      send_welcome_to_(src, roster_.count, roster_.count + 1);
      return true;
    }
    if (idx < 0 && pending_.valid && memcmp(pending_.mac, src, 6) == 0) {
      if (type != MSG_HEARTBEAT) return true;  // a tag before the first heartbeat: not ours yet, never released
      idx = commit_pending_(now);
      if (idx < 0) return true;
    }
    if (idx < 0) {
      // A car that still thinks it is ours (it missed "Forget all cars", say) keeps sending us heartbeats, and the
      // radio's own delivery receipt tells it we are here. Tell it to forget us.
      if (type == MSG_HEARTBEAT || type == MSG_TAG) release_orphan_(src, now);
      return true;
    }
    Car &c = cars_[idx];
    c.last_heard_ms = now;
    if (type == MSG_HEARTBEAT) {
      const Heartbeat *h = reinterpret_cast<const Heartbeat *>(data);
      if (c.new_boot(h->boot_id)) c.lights_due = true;
      c.carline_mv = h->carline_mv;
      c.send_fails = h->send_fails;
      c.tags_dropped = h->tags_dropped;
      c.lights_ver = h->lights_ver;
      c.lights_ma = h->lights_ma;
      if (h->lights_ver != lights_ver_) c.lights_due = true;
    } else if (type == MSG_TAG) {
      const Tag *t = reinterpret_cast<const Tag *>(data);
      c.new_boot(t->boot_id);  // a restarted car starts its numbering at 1 again: forget its old numbers
      TagAck a{};
      fill_header(a.h, MSG_TAG_ACK);
      a.seq = t->seq;
      send_(roster_.mac[idx], reinterpret_cast<uint8_t *>(&a), sizeof(a), true);  // always ack, even a repeat
      if (c.seen_seq(t->seq)) {
        dup_rx_++;
        return true;
      }
      tags_rx_++;
      handle_tag_(idx, t->tag, t->age_us, t->read_ms);
    }
    return true;
  }

  // ---- control loop, every 20 ms ----
  void tick() {
    if (!bound_) return;
    uint32_t now = esphome::millis();
    float dt = (now - last_tick_ms_) / 1000.0f;
    if (last_tick_ms_ == 0 || dt > 0.5f) dt = 0.02f;
    last_tick_ms_ = now;
    last_tick_us_.store((uint32_t) esp_timer_get_time(), std::memory_order_relaxed);

    if (!peers_ok_) add_roster_peers_();
    if (pending_del_.count > 0 && (int32_t) (now - del_at_ms_) >= 0) {
      for (uint8_t i = 0; i < pending_del_.count; i++)
        if (find_car_(pending_del_.mac[i]) < 0) esphome::espnow::global_esp_now->del_peer(pending_del_.mac[i]);
      pending_del_ = Roster{};
    }
    if (pair_mode_ != PAIR_NONE && (int32_t) (pair_until_ms_ - now) <= 0) {
      pair_mode_ = PAIR_NONE;
      if (!pending_.valid) {
        pair_note_ = known_n_ > 0 ? "pairing timed out: the listed car did not answer (powered? already paired to another brain?)"
                                  : "pairing timed out: no unpaired car answered";
        auto_pair_ = false;
      }
    }
    if (pending_.valid && (int32_t) (pending_.until_ms - now) <= 0) {  // welcomed, but it never sent a heartbeat
      if (find_car_(pending_.mac) < 0) esphome::espnow::global_esp_now->del_peer(pending_.mac);
      ESP_LOGW(BRAIN_TAG, "Pairing: %s never answered the WELCOME: not paired", mac_str(pending_.mac).c_str());
      pending_ = Pending{};
      auto_pair_ = false;
      pair_note_ = "pairing timed out: the car did not answer the WELCOME (press Pair again)";
    }
    for (auto &o : orphans_) {  // drop the radio peer we added only to send a RELEASE
      if (o.del_due && (int32_t) (now - o.del_at_ms) >= 0) {
        o.del_due = false;
        if (find_car_(o.mac) < 0 && !(pending_.valid && memcmp(pending_.mac, o.mac, 6) == 0))
          esphome::espnow::global_esp_now->del_peer(o.mac);
      }
    }

    // -- interrupt latches and the dead-man --
    fault_ = gpio_get_level(flt_gpio_) == 0;
    bool flt_hit = false;
    if (flt_edge_) {
      flt_edge_ = false;
      // not the wake-up glitch (10 ms), nor an edge from just before it woke. Unsigned: right for 71 min, not only 35
      uint32_t after_us = flt_edge_us_ - awake_us_;
      if (awake_ && (now - awake_ms_ > 60000 || (after_us > 10000 && after_us < 0xFFFF0000UL))) flt_hit = true;
    }
    if (deadman_tripped_) {
      deadman_tripped_ = false;
      ESP_LOGW(BRAIN_TAG, "Dead-man: the control loop had not run for %u ms", (unsigned) (deadman_gap_us_ / 1000));
      if (awake_ || duty_ > 0) {
        duty_ = 0;
        latch_("control loop stalled (dead-man)", HARD, STOP_DEADMAN);
      } else {
        ESP_LOGW(BRAIN_TAG, "Control loop stalled over 200 ms while the motor was off (logged only)");
      }
    }
    if (magnet_edge_) {
      magnet_edge_ = false;
      latch_("stop magnet", QUICK, STOP_MAGNET);
    }

    bool wants = run_ && speed_() > 0 && !latched_ && !hold_;
    bool moving = duty_ > 0.5f;
    bool active = wants || moving;

    // -- the train's own stop rules (never need HA) --
    // The driver's fault signal counts only while the driver is awake: what it shows asleep was not checked, and a
    // sleeping driver must not block Resume.
    if (flt_hit || (fault_ && awake_ && now - awake_ms_ > 10)) latch_("motor driver fault (FLT)", HARD, STOP_FLT);
    if (overcurrent_) latch_("motor over-current (INA260 #2 alert)", HARD, STOP_OVERCURRENT);
    // Home Assistant lost = no API connection that subscribes to states (a log viewer does not count), OR no heartbeat
    // call for 5 s (this catches a hung Home Assistant: ESPHome itself notices a dead connection only after 150 s).
    bool api_ok = esphome::api::global_api_server != nullptr &&
                  esphome::api::global_api_server->is_connected_with_state_subscription();
    if (api_ok) last_api_ms_ = now;
    if (stop_ha_lost_ && active) {
      if (now - last_api_ms_ > 5000) latch_("Home Assistant lost (no connection)", NORMAL, STOP_HA_LOST);
      else if (last_hb_ms_ == 0 || now - last_hb_ms_ > 5000)
        latch_("Home Assistant lost (no heartbeat for 5 s)", NORMAL, STOP_HA_LOST);
    }
    // Pack low only after 10 s below the threshold (a motor start pulls it down for a moment). Checked while parked
    // too, so a parked train that was left on shows it.
    if (pack_low_since_ms_ != 0 && now - pack_low_since_ms_ >= 10000) {
      char b[48];
      snprintf(b, sizeof(b), "pack low (under %.1f V for 10 s)", pack_low_v_);
      latch_(b, NORMAL, STOP_PACK_LOW);
    }
    if (!std::isnan(pack_c_) && pack_c_ > pack_hot_c_) latch_("pack hot", NORMAL, STOP_PACK_HOT);
    // A missing battery sensor is a fault, never "fine" (not checked in the first 15 s after a start).
    if (active && now > 15000) {
      if (last_pack_v_ms_ == 0 || now - last_pack_v_ms_ > 10000)
        latch_("pack voltage sensor missing (INA260 #1)", NORMAL, STOP_SENSOR_MISSING);
      else if (last_pack_c_ms_ == 0 || now - last_pack_c_ms_ > 30000)
        latch_("pack temperature sensor missing (DS18B20)", NORMAL, STOP_SENSOR_MISSING);
      // Without these readings a blocked motor is not noticed. The alert check below doesn't see it: it talks to the chip itself (31 Dec 2026)
      else if (now - motor_v_ms_ > 10000 || now - motor_i_ms_ > 10000)
        latch_("motor sensor missing (INA260 #2)", NORMAL, STOP_SENSOR_MISSING);
    }
    // INA260 #2: the over-current alert setting is checked every 10 s and set again after a chip reset.
    if (now - last_alert_check_ms_ > 10000) {
      last_alert_check_ms_ = now;
      check_alert_();
    }
    if (active && !alert_ok_) latch_("motor over-current alert not armed (INA260 #2)", NORMAL, STOP_ALERT_NOT_ARMED);
    if (check_cars_ && active) {
      for (uint8_t i = 0; i < roster_.count; i++) {
        if (now - cars_[i].last_heard_ms > 6000) {
          char b[48];
          snprintf(b, sizeof(b), "car %u silent (train split?)", i + 1);
          latch_(b, NORMAL, STOP_CAR_SILENT);
          break;
        }
      }
    }
    if (!moving) started_moving_ms_ = now;
    if (require_tags_ && moving && wants && leading_idx_() >= 0) {  // Run off or Throttle 0 = it is stopping anyway; at 20 % this was a false stop (30 Dec 2026)
      uint32_t since = std::min(age_(now, last_lead_tag_ms_), age_(now, started_moving_ms_));
      // Slow driving takes longer from card to card than the time that is set: then the track and the speed decide.
      // Holding a speed: the speed asked for decides, not the volts. Downhill at 20 % they fell below what counts as standing
      // still, the limit fell back to the time that is set, and a train rolling along was stopped.
      float lap_s = demo_.lap_any_s(holding_ ? duty_ : drive_);
      uint32_t limit = std::max(tag_timeout_ms_, (uint32_t) (derail_.quiet_s(lap_s) * 1000.0f));
      // Until the first card after a start: 3 s more, the train is still speeding up (28 Dec 2026)
      if (age_(now, last_lead_tag_ms_) > age_(now, started_moving_ms_)) limit += 3000;
      if (since > limit) latch_("leading reader silent", NORMAL, STOP_READER_SILENT);
    }
    // On the way to a stop or in the demo, only the leading reader can end the run. Dead reader = no card for 1.3 laps
    // = stop, also with "Stop if the front reader is silent" off. (The rear reader keeps the derailment watch content.)
    if (moving && !reverse_ && !latched_ && (demo_.active() || station_.active())) {
      float lap_s = demo_.lap_any_s(drive_);
      uint32_t since = std::min(age_(now, last_lead_tag_ms_), age_(now, started_moving_ms_));
      if (since > (lap_s > 0 ? (uint32_t) (std::min(lap_s, 900.0f) * 1300.0f) : 300000u))  // no lap times given: 5 minutes
        latch_("leading reader silent for a whole lap", NORMAL, STOP_READER_SILENT);
    }
    // Derailed? Forward only: the card distances are given in that direction.
    if (duty_ > 0.0f && !reverse_ && !latched_) {
      bool steady = fabsf(duty_ - last_duty_) < 0.01f;
      if (derail_.tick(dt, demo_.lap_any_s(drive_), steady, holding_ ? demo_.lap_any_s(duty_) : 0) == DerailWatch::OVERDUE && derail_on_)
        latch_("no card in time (derailed?)", QUICK, STOP_NO_CARD);
    } else {
      derail_.reset();
    }
    last_duty_ = duty_;

    // -- target and ramp --
    // On the charger: turn Run OFF (not only the motor), so nothing moves by itself once the charger is unplugged.
    if (run_ && duty_ <= 0.0f && charger_.on_charger()) {
      ESP_LOGW(BRAIN_TAG, "Run refused: the train is on its charger. Unplug it, then turn Run on again.");
      if (run_sw_ != nullptr) run_sw_->turn_off();
      run_ = false;
    }
    if (run_refused_) {
      run_refused_ = false;
      ESP_LOGW(BRAIN_TAG, "Run refused: the train is stopped (code %u). Press Resume first, then Run.", (unsigned) stop_code_);
      if (run_sw_ != nullptr) run_sw_->turn_off();
      run_ = false;
    }
    if (demo_.active()) {
      bool own_watch = !(derail_on_ && derail_ready_());  // the derailment watch covers the demo too
      if (duty_ <= 0.0f) demo_.restart_clock(now);  // not off yet: waiting for the first battery readings
      else if (station_.state() == StationStop::IDLE || station_.state() == StationStop::ARMED) {
        if (own_watch && demo_.tick(now, demo_pct_()) == DemoRun::NO_CARD) latch_("demo: no card seen in time (derailed?)", NORMAL, STOP_NO_CARD);
      }
    }
    wants = run_ && speed_() > 0 && !latched_ && !hold_;
    if (duty_ <= 0.0f && !charger_.may_start(now)) wants = false;  // charger state not known yet: wait for readings
    float target = wants ? std::min(std::min(speed_(), top_()), motor_cap_) : 0.0f;
    if (reverse_) target = std::min(target, REVERSE_MAX);
    target = station_.limit(target);  // slowing for, or stopping at, the charging point
    if (want_reverse_ != reverse_) {  // direction changes only at a standstill
      target = 0;
      if (duty_ <= 0.0f) {
        reverse_ = want_reverse_;
        last_lead_tag_ = 0;  // the other end's reader leads now: where the train stands is known again at its next card
        last_lead_seen_ms_ = 0;
        if (reverse_) dir_->turn_on(); else dir_->turn_off();
        ESP_LOGI(BRAIN_TAG, "Direction: %s", reverse_ ? "reverse" : "forward");
      }
    }
    if (target >= duty_ || latched_hard_) regen_hold_ms_ = 0;  // a regen hold belongs to one slow-down only
    if (latched_hard_) {
      duty_ = 0;  // emergency: off at once
    } else if (target > duty_) {
      if (!awake_) {
        slp_->turn_on();
        awake_ = true;
        awake_ms_ = now;
        awake_us_ = (uint32_t) esp_timer_get_time();
      }
      if (now - awake_ms_ >= 20) duty_ = std::min(target, duty_ + accel_ * dt);
    } else if (target < duty_) {
      // Only a QUICK stop (magnet, stall, derailment, update) ramps fast; a stop at a tag and every ordinary
      // slow-down (Run off, lower throttle, direction change) uses the Deceleration setting.
      float decel = decel_;
      if (latched_) decel = latched_level_ == QUICK ? QUICK_DECEL : NORMAL_DECEL;
      else if (station_.decel(duty_) > 0.0f) decel = std::max(decel_, station_.decel(duty_));  // never slower: the distance is fixed
      // Motor supply above REGEN_HOLD_V while slowing: hold the duty until it falls (3 s at most, see set_motor_v)
      bool regen = motor_v_ms_ != 0 && now - motor_v_ms_ < 1000 && motor_v_ > REGEN_HOLD_V;
      if (regen && (regen_hold_ms_ == 0 || now - regen_hold_ms_ < 3000)) {
        if (regen_hold_ms_ == 0) {
          regen_hold_ms_ = now;
          ESP_LOGW(BRAIN_TAG, "Motor supply %.1f V while slowing (regen): duty held at %.0f %%", motor_v_, duty_);
        }
      } else {
        if (!regen) regen_hold_ms_ = 0;
        duty_ = std::max(target, duty_ - decel * dt);
      }
    }
    {  // cruise control: a correction on top of the setting; nothing in reverse, while slowing for a place, or at a safety stop
      bool ok = cruise_on_ && derail_ready_() && run_ && !reverse_ && !latched_ && !limited_() &&
                (station_.state() == StationStop::IDLE || station_.state() == StationStop::ARMED);
      bool adaptive = adaptive_.ready();
      if (latched_) cruise_.cut(), adaptive_.cut(), hold_speed_.cut();
      if (duty_ <= 0.0f || reverse_) cruise_.lost(), adaptive_.lost(), hold_speed_.lost();
      // The lowest speed is a real speed, not a voltage: downhill the voltage may go below it, or the train would run away
      holding_ = ok && hold_speed_.ready();
      float trim = hold_speed_.ready() ? hold_speed_.tick(dt, now, ok, duty_) / full_v_ * 100.0f
                   : adaptive          ? adaptive_.tick(dt, ok, duty_, target_fps_())
                                       : cruise_.tick(dt, ok, duty_);
      drive_ = duty_ > 0.0f ? clamp_(duty_ + trim, 0, motor_max_v_ / full_v_ * 100.0f) : 0.0f;
    }
    pwm_->set_level(std::min(1.0f, drive_ / 100.0f * power_scale_(now, dt)));
    if (station_.tick(now, duty_)) {  // standing at (or near) the charging point: Run off, so it can be charged
      static const char *const NOTES[StationStop::PLACES][3] = {
          {"at the charging point", "stopped past the charging point (slow-down card missed)", "stopped: charging point card not seen"},
          {"at the maintenance point", "stopped past the maintenance point (slow-down card missed)", "stopped: maintenance point card not seen"}};
      auto r = station_.result();
      station_note_ = NOTES[station_.place()][r == StationStop::AT_POINT ? 0 : r == StationStop::LATE ? 1 : 2];
      ESP_LOGI(BRAIN_TAG, "%s", station_note_);
      if (run_sw_ != nullptr) run_sw_->turn_off();
      run_ = false;
    }
    if (duty_ > 0) stopped_ms_ = now, odo_.sec += dt;
    else lap_from_ms_ = 0;
    // The driver sleeps (= the train coasts) at once after a HARD stop; otherwise only when Run is off and the train
    // has stood still for 2 s. While Run is on it stays awake: PWM low = brake, so a train stopped on a slope does
    // not roll.
    if (latched_hard_ && awake_) {
      sleep_driver_();
    } else if (awake_ && !run_ && duty_ <= 0 && now - stopped_ms_ > 2000) {
      sleep_driver_();
    }
    if (!latched_ && !hold_) {
      if (charger_.on_charger() && duty_ <= 0) publish_reason_("on the charger: unplug it before driving");
      else if (list_note_ != nullptr && duty_ <= 0) publish_reason_(list_note_);
      else if (boot_note_active_ && duty_ <= 0) publish_reason_(boot_note_);
      else if (station_note_ != nullptr && !run_) publish_reason_(station_note_);
      else if (duty_ > 0 && demo_.active() && (station_.state() == StationStop::IDLE || station_.state() == StationStop::ARMED))
        publish_reason_(station_.active() ? std::string("demo: last lap, will stop at the ") + place_name_(station_.place()) + " point"
                                          : "demo: lap " + std::to_string(demo_.lap()) + " of " + std::to_string(demo_.laps()));
      else if (duty_ > 0 && station_.state() == StationStop::ARMED) publish_reason_(std::string("running, will stop at the ") + place_name_(station_.place()) + " point");
      else if (duty_ > 0 && station_.active()) publish_reason_(std::string("slowing down for the ") + place_name_(station_.place()) + " point");
      else if (duty_ > 0) publish_reason_(limited_() ? "running (pack current limited)" : "running");
      else publish_reason_(run_ ? "ready" : "stopped (Run is off)");
    }

    // -- settings and the roster are saved to flash only while the motor driver sleeps: a flash write stalls the loop --
    if (!awake_ && duty_ <= 0 && odo_.sec != odo_saved_ && odo_pref_.save(&odo_)) odo_saved_ = odo_.sec, sync_due_ = true;
    if (!awake_ && duty_ <= 0 && (sync_due_ || now - last_sync_ms_ > 60000)) {
      esphome::global_preferences->sync();
      last_sync_ms_ = now;
      sync_due_ = false;
      last_tick_us_.store((uint32_t) esp_timer_get_time(), std::memory_order_relaxed);
    }

    // -- the small LEDs on the cars' boards stay dark while the train runs (not after a safety stop: then they help) --
    if (bool running = run_ && !latched_; running != running_told_) {
      running_told_ = running;
      bump_lights_();
      loco_changed_();
    }

    // -- lights to the cars, at most one message per car per tick --
    for (uint8_t i = 0; i < roster_.count; i++) {
      if (cars_[i].lights_due) {
        cars_[i].lights_due = false;
        send_lights_(i);
      }
    }
    if (loco_valid_ && loco_due_) {
      loco_due_ = false;
      send_loco_lights_();
    }
  }

  // ---- for the HA sensors ----
  float duty() const { return duty_; }        // % of full speed (100 % = full_v_ volts)
  float motor_out_v() const { return drive_ / 100.0f * scale_ * (pack_v_ > 0 ? pack_v_ : 0); }
  float pack_i() const { return pack_i_; }   // last raw pack reading, A (negative = charging); NAN until the first
  bool safety_stop() const { return latched_; }
  bool held() const { return hold_; }
  float lap_s() const { return lap_s_; }   // NAN until the first whole lap
  bool on_charger() const { return charger_.on_charger(); }
  int stop_code() const { return latched_ ? stop_code_ : 0; }
  bool fault_level() const { return gpio_get_level(flt_gpio_) == 0; }
  bool magnet_level() const { return gpio_get_level(magnet_gpio_) == 0; }
  int cars_online() const {
    int n = 0;
    uint32_t now = esphome::millis();
    for (uint8_t i = 0; i < roster_.count; i++)
      if (cars_[i].last_heard_ms != 0 && now - cars_[i].last_heard_ms < 6000) n++;
    return n;
  }
  int cars_paired() const { return roster_.count; }
  // One word per car, front to last: which cars report in (heard within 6 s, the same rule as cars_online()).
  std::string cars_connected_text() const {
    if (roster_.count == 0) return "no cars paired";
    std::string s;
    uint32_t now = esphome::millis();
    for (uint8_t i = 0; i < roster_.count; i++) {
      if (i) s += ", ";
      s += car_name_(i);
      s += cars_[i].last_heard_ms != 0 && now - cars_[i].last_heard_ms < 6000 ? ": connected" : ": NOT CONNECTED";
    }
    return s.size() > 250 ? s.substr(0, 250) : s;
  }
  bool heard_(uint8_t i) const { return cars_[i].last_heard_ms != 0 && esphome::millis() - cars_[i].last_heard_ms < 6000; }
  float lowest_carline_v() const {  // a silent car's last value doesn't count, here and below
    float v = NAN;
    for (uint8_t i = 0; i < roster_.count; i++)
      if (heard_(i) && cars_[i].carline_mv > 0 && (std::isnan(v) || cars_[i].carline_mv / 1000.0f < v)) v = cars_[i].carline_mv / 1000.0f;
    return v;
  }
  // One car's own readings, by its name in car_names (never by position: pairing order may differ).
  // NAN (HA: unknown) when that car has not been heard for 6 s, so a dead car never keeps its last good value.
  float car_volts(const char *name) const {
    int i = car_by_name_(name);
    return i >= 0 && cars_[i].carline_mv > 0 ? cars_[i].carline_mv / 1000.0f : NAN;
  }
  float car_lights_ma(const char *name) const {
    int i = car_by_name_(name);
    return i >= 0 ? (float) cars_[i].lights_ma : NAN;
  }
  float highest_car_lights_ma() const {
    float v = NAN;
    for (uint8_t i = 0; i < roster_.count; i++)
      if (heard_(i) && (std::isnan(v) || cars_[i].lights_ma > v)) v = cars_[i].lights_ma;
    return v;
  }
  float lights_limit_pct() const { return lights_scale_ * 100.0f; }
  float motor_cap_pct() const { return motor_cap_; }
  uint32_t tags_rx() const { return tags_rx_; }
  uint32_t dup_rx() const { return dup_rx_; }
  uint32_t send_fails() const {
    uint32_t n = send_fails_;
    for (uint8_t i = 0; i < roster_.count; i++) n += cars_[i].send_fails;
    return n;
  }
  uint32_t tags_dropped() const {
    uint32_t n = 0;
    for (uint8_t i = 0; i < roster_.count; i++) n += cars_[i].tags_dropped;
    return n;
  }
  uint32_t heartbeats() const { return hb_count_; }
  float lead_interval_s() const { return lead_interval_s_; }
  std::string roster_text() const {
    std::string s;
    for (uint8_t i = 0; i < roster_.count; i++) {
      if (i) s += "; ";
      s += std::to_string(i + 1);
      if (i == 0) s += " front";
      if (roster_.has_last && i == roster_.count - 1) s += " last";
      s += ": " + mac_str(roster_.mac[i]);
    }
    if (s.empty()) s = "none";
    if (pairing()) {
      char b[48];
      snprintf(b, sizeof(b), " | PAIRING (%u s left)", (unsigned) ((pair_until_ms_ - esphome::millis()) / 1000));
      s += b;
    }
    bool old = pair_note_.find("for 10 min") != std::string::npos && esphome::millis() - update_note_ms_ > 600000;
    if (!pair_note_.empty() && !old) s += " | " + pair_note_;
    return s.size() > 250 ? s.substr(0, 250) : s;
  }
  bool pairing() const { return pair_mode_ != PAIR_NONE && (int32_t) (pair_until_ms_ - esphome::millis()) > 0; }

 private:
  enum Severity : uint8_t { NORMAL = 0, QUICK = 1, HARD = 2 };  // ordered: a stronger latch replaces a weaker one
  static constexpr float NORMAL_DECEL = 20.0f;  // % per second: a normal stop from 60 % takes 3 s
  static constexpr float REVERSE_MAX = 30.0f;   // % speed limit in reverse, whatever Throttle says
  static constexpr float QUICK_DECEL = 100.0f;  // controlled but fairly quick: from 60 % in 0.6 s
  static constexpr uint32_t DEADMAN_US = 200000;
  static constexpr float REGEN_HOLD_V = 27.0f;  // hold the duty above this motor supply voltage
  static constexpr float SAG_MARGIN_V = 2.0f;   // motor supply this far below the pack while driving = Q1 is turning off

  // A car that was sent a WELCOME but has not yet answered with a heartbeat (not in the roster yet)
  struct Pending {
    bool valid{false};
    uint8_t mac[6]{};
    uint16_t boot_id{0};
    PairMode mode{PAIR_NONE};
    uint32_t until_ms{0};
  };
  // Cars we sent a RELEASE to (not in the roster): at most one per 5 s each, and the temporary radio peer
  struct Orphan {
    uint8_t mac[6]{};
    uint32_t last_ms{0};
    uint32_t del_at_ms{0};
    bool del_due{false};
  };

  struct Roster {
    uint8_t count{0};
    uint8_t has_last{0};  // 1 = the car at count-1 was paired with "Pair last car" (rear reader, end lights)
    uint8_t mac[MAX_CARS][6]{};
  };
  struct Car {
    uint32_t last_heard_ms{0};
    uint16_t carline_mv{0};
    uint16_t send_fails{0};
    uint16_t tags_dropped{0};
    uint16_t lights_ver{0};
    uint16_t lights_ma{0};
    uint16_t boot_id{0};
    bool lights_due{false};
    std::array<uint16_t, 8> seqs{};
    uint8_t seq_pos{0};
    // true when the car has restarted since we last heard it: its tag seq starts at 1 again
    bool new_boot(uint16_t id) {
      if (id == boot_id) return false;
      boot_id = id;
      seqs.fill(0);
      seq_pos = 0;
      return true;
    }
    bool seen_seq(uint16_t s) {
      for (auto x : seqs)
        if (x == s && s != 0) return true;
      seqs[seq_pos] = s;
      seq_pos = (seq_pos + 1) % seqs.size();
      return false;
    }
  };

  // The time stamp is 32 bits in an atomic, so the timer task never reads a half-written value. The unsigned
  // difference survives the counter wrapping around. The flag is set on EVERY trip; tick() decides what it means.
  static void deadman_cb_(void *arg) {
    Brain *b = static_cast<Brain *>(arg);
    // Read the last tick FIRST, then the clock. The other way round, a tick on the other core in between is "newer than now",
    // the unsigned difference becomes huge, and a healthy train is stopped (twice on 28 Dec 2026). A real stall is under 35 min,
    // so the signed comparison is right as well.
    uint32_t last = b->last_tick_us_.load(std::memory_order_acquire);
    uint32_t gap = (uint32_t) esp_timer_get_time() - last;
    if ((int32_t) gap > (int32_t) DEADMAN_US) {
      gpio_set_level(b->slp_gpio_, 0);  // G2 asleep = motor off, whatever the loop is doing
      b->deadman_gap_us_ = gap;
      b->deadman_tripped_ = true;
    }
  }
  static void IRAM_ATTR flt_isr_(void *arg) {
    Brain *b = static_cast<Brain *>(arg);
    b->flt_edge_us_ = (uint32_t) esp_timer_get_time();
    b->flt_edge_ = true;
  }
  static void IRAM_ATTR magnet_isr_(void *arg) { static_cast<Brain *>(arg)->magnet_edge_ = true; }

  static float clamp_(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

  static const char *reset_reason_() {
    switch (esp_reset_reason()) {
      case ESP_RST_POWERON: return "power on";
      case ESP_RST_SW: return "Restart button or update";
      case ESP_RST_PANIC: return "CRASH";
      case ESP_RST_INT_WDT:
      case ESP_RST_TASK_WDT:
      case ESP_RST_WDT: return "WATCHDOG";
      case ESP_RST_BROWNOUT: return "BROWN-OUT";
      case ESP_RST_EXT: return "reset pin";
      case ESP_RST_DEEPSLEEP: return "deep sleep";
      default: return "other";
    }
  }

  int find_car_(const uint8_t *mac) const {
    for (uint8_t i = 0; i < roster_.count; i++)
      if (memcmp(roster_.mac[i], mac, 6) == 0) return i;
    return -1;
  }
  int rear_idx_() const { return roster_.has_last ? roster_.count - 1 : -1; }
  // The reader at the head of the train: the front car's going forward, the last car's in reverse (none if no last car)
  int leading_idx_() const { return reverse_ ? rear_idx_() : (roster_.count > 0 ? 0 : -1); }

  void add_roster_peers_() {
    for (uint8_t i = 0; i < roster_.count; i++)
      if (esphome::espnow::global_esp_now->add_peer(roster_.mac[i]) != ESP_OK) return;  // ESP-NOW not up yet
    peers_ok_ = true;
    if (roster_.count > 0) ESP_LOGI(BRAIN_TAG, "%u car peer(s) added", roster_.count);
  }

  void sleep_driver_() {
    slp_->turn_off();
    awake_ = false;
  }

  bool lights_on_() const { return lamps_ > 0 || end_lights_ || rgb_[0] > 0 || rgb_[1] > 0 || rgb_[2] > 0; }
  bool limited_() const { return motor_cap_ < 100.0f || lights_scale_ < 1.0f; }

  void pair_refuse_(const char *why) {
    pair_note_ = std::string("pairing refused: ") + why;
    ESP_LOGW(BRAIN_TAG, "%s", pair_note_.c_str());
  }

  // A stronger stop (NORMAL < QUICK < HARD) replaces a weaker one, in Status and in the ramp; otherwise the first
  // reason stays.
  // How long ago, also when the clock started again at 0 in between (after 49.7 days). A time a moment after `now` counts as now.
  static uint32_t age_(uint32_t now, uint32_t t) { return t - now < 1000u ? 0 : now - t; }
  void latch_(const char *why, Severity s, uint8_t code) {
    if (s == HARD) latched_hard_ = true;
    if (latched_ && s <= latched_level_) return;
    latched_ = true;
    station_.cancel();
    demo_.cancel();
    latched_level_ = s;
    stop_code_ = code;
    ESP_LOGW(BRAIN_TAG, "STOP: %s", why);
    publish_reason_(std::string("STOP: ") + why);
  }

  void publish_reason_(const std::string &r) {
    if (r == last_reason_) return;
    last_reason_ = r;
    if (reason_ts_ != nullptr) reason_ts_->publish_state(r);
  }

  bool arm_alert_() {
    if (bus_ == nullptr) return false;
    uint16_t lim = (uint16_t) (motor_alert_a_ / 0.00125f);  // 1.25 mA per bit
    uint8_t a[3] = {0x07, (uint8_t) (lim >> 8), (uint8_t) (lim & 0xFF)};  // Alert Limit first
    uint8_t m[3] = {0x06, 0x80, 0x00};  // Mask/Enable: OCL, active low, not latched (the brain latches)
    // Configuration: the average of 64 readings (0.075 s, so each one asked for is new) instead of one of 0.5 ms: the motor's current jumps with every turn of its
    // commutator, and the cruise control works out the speed from it. The alert has a 300 ms filter anyway
    uint8_t c[3] = {0x00, 0x66, 0xDF};
    if (bus_->write(0x41, c, 3) != esphome::i2c::ERROR_OK) return false;
    return bus_->write(0x41, a, 3) == esphome::i2c::ERROR_OK && bus_->write(0x41, m, 3) == esphome::i2c::ERROR_OK;
  }
  void check_alert_() {
    if (bus_ == nullptr) return;
    uint16_t lim = (uint16_t) (motor_alert_a_ / 0.00125f);
    uint8_t reg = 0x06, me[2] = {0, 0}, li[2] = {0, 0};
    bool ok = bus_->write_readv(0x41, &reg, 1, me, 2) == esphome::i2c::ERROR_OK;
    reg = 0x07;
    ok = ok && bus_->write_readv(0x41, &reg, 1, li, 2) == esphome::i2c::ERROR_OK;
    uint16_t mask = (me[0] << 8) | me[1];
    uint16_t limit = (li[0] << 8) | li[1];
    if (ok && (mask & 0xFC03) == 0x8000 && limit == lim) {  // config bits only (the flag bits 4-2 come and go)
      alert_ok_ = true;
      return;
    }
    alert_ok_ = arm_alert_();
    ESP_LOGW(BRAIN_TAG, "INA260 #2 alert was not armed (chip reset?): re-armed %s", alert_ok_ ? "OK" : "FAILED");
  }

  void handle_tag_(int idx, uint32_t tag, uint32_t age_us, uint16_t read_ms) {
    uint32_t now = esphome::millis();
    uint32_t seen_ms = now - age_us / 1000;
    char b[64];
    snprintf(b, sizeof(b), "%u (read %u ms, %u ms ago)", (unsigned) tag, (unsigned) read_ms, (unsigned) (age_us / 1000));
    bool front = idx == 0;
    bool rear = idx == rear_idx_();
    bool leading = idx == leading_idx_();
    const char *reader = front ? "front" : (rear ? "rear" : "middle");
    ESP_LOGI(BRAIN_TAG, "Tag %s from car %d (%s%s)", b, idx + 1, reader, leading ? ", leading" : "");
    if (front && front_ts_ != nullptr) front_ts_->publish_state(b);
    if (rear && rear_ts_ != nullptr) rear_ts_->publish_state(b);
    if ((front || rear) && duty_ > 0.0f && !reverse_ && !latched_ &&
        derail_.on_card(front ? 0 : 1, tag, seen_ms, now) == DerailWatch::SLOW) {
      ESP_LOGW(BRAIN_TAG, "Too slow between two cards: %.0f %% of the normal time", derail_.ratio() * 100.0f);
      if (derail_on_) latch_("too slow between the cards (derailed?)", QUICK, STOP_LAP_SLOW);
    }
    // After a gap in the radio an older card can arrive last: it must not move the train back
    // (only soon after the last report: after 24.8 days of standing the clock's difference turns negative, and no card would count)
    bool older = leading && last_lead_seen_ms_ != 0 && now - last_lead_tag_ms_ < 15000 && (int32_t) (seen_ms - last_lead_seen_ms_) < 0;
    if (leading && !older && duty_ > 0.0f && !reverse_ && !latched_ && derail_ready_()) {
      int i = derail_.place(tag), was = derail_.place(last_lead_tag_);
      float ft = i >= 0 && was >= 0 ? derail_.distance(was, i) : 0.0f;
      bool next = was >= 0 && i == (was + 1) % derail_.count();
      if (i >= 0 && hold_speed_.ready()) {
        bool drags = tag != last_lead_tag_ && hold_speed_.on_card(i, next, ft, seen_ms, now, derail_.at(i));
        ESP_LOGI(BRAIN_TAG, "Speed: want %.2f, cards %.2f, motor %.2f ft/s, %.1f V, motor scale %.3f, pull %+.2f A", target_fps_(),
                 derail_.speed_fps(), hold_speed_.fps(), motor_out_v(), hold_speed_.scale(), hold_speed_.over());
        if (drags && derail_on_ && holding_) latch_("the motor pulls much harder than usual here (derailed?)", QUICK, STOP_LAP_SLOW);
      } else if (i >= 0 && adaptive_.ready()) adaptive_.on_card(derail_.at(i), ft, next, seen_ms, now, target_fps_(), duty_);
      else if (i >= 0) cruise_.on_card(i, ft, next, seen_ms, target_fps_(), duty_);
    }
    if (leading && !older && last_lead_tag_ != 0 && tag != last_lead_tag_ && (duty_ > 0.0f || now - stopped_ms_ < 5000)) {
      int i = derail_.place(tag), was = derail_.place(last_lead_tag_);
      if (i >= 0 && was >= 0) odo_.ft += reverse_ ? derail_.distance(i, was) : derail_.distance(was, i);
    }
    if (leading) {
      // A late resend carries an older time: never a negative (wrapped) interval
      if (tag != last_lead_tag_ && last_lead_seen_ms_ != 0 && (int32_t) (seen_ms - last_lead_seen_ms_) > 0)
        lead_interval_s_ = (seen_ms - last_lead_seen_ms_) / 1000.0f;
      bool again = tag == last_lead_tag_;  // the card it stands on, read once more when it starts
      if (!older) last_lead_tag_ = tag, last_lead_seen_ms_ = seen_ms;
      last_lead_tag_ms_ = now;
      if (!again && tag == station_.stop_card(StationStop::CHARGING)) {  // a whole lap without stopping, from charging point to charging point
        if (lap_from_ms_ != 0) lap_s_ = (seen_ms - lap_from_ms_) / 1000.0f;
        lap_from_ms_ = duty_ > 0 ? seen_ms : 0;
      }
      station_.on_card(tag, now);
      if (demo_.active() && (station_.state() == StationStop::IDLE || station_.state() == StationStop::ARMED)) {
        float pct = demo_pct_();
        auto ev = demo_.on_card(tag, seen_ms, pct, duty_ > pct - 0.5f && duty_ < pct + 0.5f);
        if (ev == DemoRun::LAP_SLOW && !(derail_on_ && derail_ready_())) latch_("demo: lap too slow (derailed?)", NORMAL, STOP_LAP_SLOW);
        else if (ev == DemoRun::NO_POINT) latch_("demo: charging-point card not read for 3 laps", NORMAL, STOP_READER_SILENT);
        else if (demo_.last_lap() && !station_.active()) station_.arm();  // not if a person already sent it somewhere
      }
      if (stop_at_tag_ != 0 && tag == stop_at_tag_ && !hold_) {
        hold_ = true;
        demo_.cancel();
        stop_at_tag_ = 0;  // one-shot: it disarms once it fires
        if (stop_text_ != nullptr) stop_text_->publish_state("");
        snprintf(b, sizeof(b), "held at tag %u", (unsigned) tag);
        publish_reason_(b);
        ESP_LOGI(BRAIN_TAG, "Stop at tag %u: held (Release hold, or Run off and on, to go)", (unsigned) tag);
      }
    }
    if (tag_cb_) tag_cb_(idx + 1, reader, tag, tags_rx_, age_us / 1000);
  }

  // The speed asked for now: the demo's own, else Throttle (on the way to the charging point at least the crawl speed)
  float speed_() const {
    if (demo_.active()) return at_least_(demo_.speed());
    if (throttle_ <= 0 && !station_.active()) return 0;  // Throttle 0 = stand, also with a track speed set
    float pct = cruise_on_ && track_fps_ > 0 && !in_reverse() && derail_ready_() ? pct_for_(track_fps_) : throttle_;
    return at_least_(station_.active() ? std::max(pct, station_.crawl()) : pct);
  }
  float at_least_(float pct) const { return pct > 0 && !in_reverse() ? std::max(pct, min_run_) : pct; }
  // The setting that normally gives this speed (the lap times the other way round)
  float pct_for_(float fps) const {
    float lo = 0, hi = 100;
    for (int i = 0; i < 14; i++) {
      float m = (lo + hi) / 2, s = demo_.lap_any_s(m);
      if (s > 0 && derail_.lap_ft() / s > fps) hi = m; else lo = m;
    }
    return hi;
  }
  float top_() const { return at_least_(max_); }  // "Max throttle", also not below the lowest speed
  // Full speed (100 %) = full_v_ volts at the motor, whatever the battery has left: share of the battery
  // voltage to use at 100 %. Follows the battery slowly (2 s), so a voltage dip never makes the train jerk. No fresh
  // reading: a full battery (25.2 V) is assumed, so the motor never gets more than full_v_.
  float power_scale_(uint32_t now, float dt) {
    float v = last_pack_v_ms_ != 0 && now - last_pack_v_ms_ < 5000 && pack_v_ > 15.0f ? pack_v_ : 25.2f;
    float want = std::min(1.0f, full_v_ / v);
    if (duty_ <= 0.0f) scale_ = want;
    else scale_ += (want - scale_) * std::min(1.0f, dt / 2.0f);
    return scale_;
  }
  // The derailment watch needs the cards, the length of the lap AND the normal lap times
  bool derail_ready_() const { return derail_.ready() && demo_.has_table(); }
  float target_fps_() const {
    float s = demo_.lap_any_s(duty_);
    return s > 0 ? derail_.lap_ft() / s : 0.0f;
  }
  float demo_pct_() const { return std::min(at_least_(demo_.speed()), top_()); }
  // Standing with the front reader on that place's card (not known after a power on, until a card is read)
  bool at_point_(StationStop::Place p) const {
    return duty_ <= 0.0f && !reverse_ && last_lead_tag_ != 0 && last_lead_tag_ == station_.stop_card(p);
  }
  static const char *place_name_(StationStop::Place p) { return p == StationStop::MAINTENANCE ? "maintenance" : "charging"; }

  void bump_lights_() {
    lights_ver_++;
    if (lights_ver_ == 0) lights_ver_ = 1;
    for (auto &c : cars_) c.lights_due = true;
  }

  void send_lights_(uint8_t idx) {
    LightsRun m{};
    Lights &l = m.l;
    m.running = running_told_;
    fill_header(l.h, MSG_LIGHTS);
    l.ver = lights_ver_;
    float k = lights_scale_;  // the battery current limit dims every car the same
    bool last = idx == rear_idx_();
    // READER cars (front and last) can be kept fully on or fully off: the lamp chip's 1 kHz dimming can reach the tag
    // reader's supply. Any level = fully on; the current limit's dimming turns them off below 50 %.
    bool reader = idx == 0 || last;
    bool no_dim = reader && !dim_readers_;  // "Dim reader cars" switched off
    uint8_t lamp = lamp_level_(lamps_ / 255.0f * k);
    if (no_dim) lamp = lamps_ > 0 && k >= 0.5f ? 255 : 0;
    for (int ch = 0; ch < 16; ch++) l.lamp[ch] = lamp;
    if (last) {  // J2 outputs 0 and 1 = left and right end lights, at their own level
      uint8_t end = end_lights_ ? lamp_level_(end_level_ / 255.0f * k) : 0;
      if (no_dim) end = end > 0 && k >= 0.5f ? 255 : 0;
      l.lamp[0] = l.lamp[1] = end;
    }
    l.no_pwm = no_dim ? 1 : 0;
    for (int c = 0; c < 3; c++) l.rgb[c] = (uint8_t) (rgb_[c] * k);
    uint8_t mx = std::max(l.rgb[0], std::max(l.rgb[1], l.rgb[2]));
    l.strip_level = mx;
    l.strip_on = mx > 0;
    send_(roster_.mac[idx], reinterpret_cast<uint8_t *>(&m), sizeof(m), false);
  }

  float loco_reading_(int16_t v) const {
    return !loco_connected() || v == LOCO_NO_READING ? NAN : v / 10.0f;
  }
  // A loco lamp changed: a new version (never 0, which the loco uses for "nothing from the brain yet") and send it.
  void loco_changed_() {
    loco_ver_++;
    if (loco_ver_ == 0) loco_ver_ = 1;
    loco_due_ = true;
  }
  // Channel 0 = the headlight, 1 = the cab light. Each dimmable, 0-255.
  void send_loco_lights_() {
    if (!esp_now_is_peer_exist(loco_mac_) && esphome::espnow::global_esp_now->add_peer(loco_mac_) != ESP_OK) {
      loco_due_ = true;  // ESP-NOW not up yet: try again next tick
      return;
    }
    LightsRun m{};
    Lights &l = m.l;
    m.running = running_told_;
    fill_header(l.h, MSG_LIGHTS);
    l.ver = loco_ver_;
    l.lamp[0] = headlight_;
    l.lamp[1] = cab_light_;
    l.no_pwm = 0;  // the loco has no tag reader, so its lamps may dim
    send_(loco_mac_, reinterpret_cast<uint8_t *>(&m), sizeof(m), false);
  }

  void send_welcome_(int idx) {
    send_welcome_to_(roster_.mac[idx], idx, roster_.count);
    cars_[idx].lights_due = true;
  }
  void send_welcome_to_(const uint8_t *mac, uint8_t index, uint8_t count) {
    Welcome w{};
    fill_header(w.h, MSG_WELCOME);
    w.train = train_;
    w.index = index;
    w.count = count;
    if (!esp_now_is_peer_exist(mac)) esphome::espnow::global_esp_now->add_peer(mac);
    send_(mac, reinterpret_cast<uint8_t *>(&w), sizeof(w), true);
  }

  // The welcomed car answered with its first heartbeat: now it joins the roster (and flash).
  int commit_pending_(uint32_t now) {
    if (roster_.count >= MAX_CARS) {
      pending_ = Pending{};
      return -1;
    }
    int idx = roster_.count;
    memcpy(roster_.mac[idx], pending_.mac, 6);
    roster_.count++;
    if (pending_.mode == PAIR_LAST) roster_.has_last = 1;
    pref_.save(&roster_);
    sync_due_ = true;  // written to flash while the motor driver sleeps
    cars_[idx] = Car{};
    cars_[idx].new_boot(pending_.boot_id);
    cars_[idx].last_heard_ms = now;
    cars_[idx].lights_due = true;
    pair_note_ = std::string("paired car ") + std::to_string(idx + 1) + (pending_.mode == PAIR_FRONT ? " (front)" :
                 (pending_.mode == PAIR_LAST ? " (last)" : ""));
    ESP_LOGI(BRAIN_TAG, "Paired car %d: %s", idx + 1, mac_str(roster_.mac[idx]).c_str());
    pending_ = Pending{};
    pair_mode_ = PAIR_NONE;
    pair_until_ms_ = now;
    if (auto_pair_) {  // "Pair whole train": straight on to the next car on the list
      if (roster_.count < known_n_ && !roster_.has_last) {
        pair(roster_.count + 1 == known_n_ ? PAIR_LAST : PAIR_NEXT);
        if (pair_mode_ == PAIR_NONE) auto_pair_ = false;  // refused: the note says why
      } else {
        auto_pair_ = false;
        pair_note_ = "whole train paired: " + std::to_string(roster_.count) + " cars";
        ESP_LOGI(BRAIN_TAG, "Whole train paired: %u cars", roster_.count);
      }
    }
    return idx;
  }
  // The car due at the current Pair press, from the car list (known_n_ > 0 only).
  const uint8_t *expected_car_() const {
    if (pair_mode_ == PAIR_LAST) return known_[known_n_ - 1];
    if (pair_mode_ == PAIR_FRONT || roster_.count >= known_n_) return known_[0];
    return known_[roster_.count];
  }
  // Everyday name of the car at roster place i: looked up by its radio MAC, so an odd pairing order never misnames a car.
  std::string car_name_(uint8_t i) const {
    for (uint8_t k = 0; k < known_n_ && k < names_n_; k++)
      if (memcmp(known_[k], roster_.mac[i], 6) == 0) return names_[k];
    return "car " + std::to_string(i + 1);
  }
  // Roster place of the car with this name, or -1 when it is not paired or not heard within 6 s.
  int car_by_name_(const char *name) const {
    uint32_t now = esphome::millis();
    for (uint8_t i = 0; i < roster_.count; i++)
      if (car_name_(i) == name) return cars_[i].last_heard_ms != 0 && now - cars_[i].last_heard_ms < 6000 ? i : -1;
    return -1;
  }

  // RELEASE to a car that is not ours but sends to us, at most once per 5 s per car. The radio peer is added only for
  // the send and dropped a second later. A car obeys RELEASE only from the brain it is paired with, so a car of
  // another train, or one in the middle of pairing (it only broadcasts), is never freed by this.
  void release_orphan_(const uint8_t *src, uint32_t now) {
    Orphan *slot = nullptr;
    for (auto &o : orphans_)
      if (o.last_ms != 0 && memcmp(o.mac, src, 6) == 0) slot = &o;
    if (slot != nullptr && now - slot->last_ms < 5000) return;
    if (slot == nullptr) {  // a free entry, or the one released longest ago
      slot = &orphans_[0];
      for (auto &o : orphans_) {
        uint32_t age = o.last_ms == 0 ? UINT32_MAX : now - o.last_ms;
        uint32_t best = slot->last_ms == 0 ? UINT32_MAX : now - slot->last_ms;
        if (age > best) slot = &o;
      }
      if (slot->del_due && find_car_(slot->mac) < 0) esphome::espnow::global_esp_now->del_peer(slot->mac);
      *slot = Orphan{};
      memcpy(slot->mac, src, 6);
    }
    slot->last_ms = now;
    bool had_peer = esp_now_is_peer_exist(src);
    if (!had_peer) esphome::espnow::global_esp_now->add_peer(src);
    Release m{};
    fill_header(m.h, MSG_RELEASE);
    send_(src, reinterpret_cast<uint8_t *>(&m), sizeof(m), true);
    if (!had_peer) {
      slot->del_due = true;
      slot->del_at_ms = now + 1000;
    }
    orphan_releases_++;
    ESP_LOGW(BRAIN_TAG, "Car %s is not in the roster but sends to this brain: told it to forget this brain",
             mac_str(src).c_str());
  }

  // Routine messages share a limit of 20 per second; urgent ones (acks, welcome, release) have their own, 40 per second.
  void send_(const uint8_t *to, const uint8_t *data, size_t len, bool urgent) {
    uint32_t now = esphome::millis();
    if (!(urgent ? urgent_limiter_.allow(now) : limiter_.allow(now))) {
      // lights are resent when the next heartbeat shows the old version; a car resends an unacked tag report
      return;
    }
    esp_err_t err = esphome::espnow::global_esp_now->send(to, data, len, [this](esp_err_t st) {
      if (st != ESP_OK) send_fails_++;
    });
    if (err != ESP_OK) send_fails_++;
  }

  // wiring
  bool bound_{false};
  uint8_t train_{0};
  esphome::output::FloatOutput *pwm_{nullptr};
  esphome::output::BinaryOutput *dir_{nullptr};
  esphome::output::BinaryOutput *slp_{nullptr};
  gpio_num_t slp_gpio_{GPIO_NUM_NC}, flt_gpio_{GPIO_NUM_NC}, magnet_gpio_{GPIO_NUM_NC};
  esphome::i2c::I2CBus *bus_{nullptr};
  esphome::switch_::Switch *run_sw_{nullptr};
  esphome::text::Text *stop_text_{nullptr};
  esphome::text_sensor::TextSensor *reason_ts_{nullptr}, *front_ts_{nullptr}, *rear_ts_{nullptr};
  esphome::ESPPreferenceObject pref_;
  esp_timer_handle_t deadman_timer_{nullptr};
  TagCallback tag_cb_;
  struct Odo { float start{0}, start_h{0}; double ft{0}, sec{0}; } odo_;
  double odo_saved_{-1};
  esphome::ESPPreferenceObject odo_pref_;
  std::function<void(std::string)> motor_cb_;
  std::string motor_txt_;
  int motor_n_{0};
  bool motor_log_{false};

  // settings
  bool run_{false}, run_refused_{false}, check_cars_{true}, stop_ha_lost_{true}, require_tags_{false}, dim_readers_{false};
  float throttle_{0}, max_{80}, min_run_{0}, accel_{10}, decel_{10};
  bool want_reverse_{false}, reverse_{false};
  uint32_t tag_timeout_ms_{10000};
  uint32_t stop_at_tag_{0};
  StationStop station_;
  const char *station_note_{nullptr};
  DemoRun demo_;
  DerailWatch derail_;             // too slow from card to card = derailed (derail_watch.h)
  bool derail_on_{true};
  float last_duty_{0};
  Cruise cruise_;
  AdaptiveCruise adaptive_;
  SpeedHold hold_speed_;
  float track_fps_{0};
  bool holding_{false};
  bool cruise_on_{false};
  float drive_{0}, motor_max_v_{18.0f};  // drive_ = the setting with the cruise control's correction
  float pack_low_v_{19.8f}, pack_hot_c_{55.0f}, pack_max_a_{4.5f}, motor_alert_a_{2.0f}, motor_stall_a_{2.0f};

  // inputs
  bool fault_{false}, overcurrent_{false};
  float pack_v_{0}, pack_i_{NAN}, pack_c_{NAN}, motor_supply_i_{NAN};
  uint32_t last_pack_v_ms_{0}, last_pack_c_ms_{0}, pack_low_since_ms_{0};
  uint32_t last_hb_ms_{0}, hb_count_{0};
  uint8_t over_n_{0}, sag_n_{0};
  uint32_t stall_since_ms_{0};
  float motor_v_{NAN};
  uint32_t motor_v_ms_{0}, motor_i_ms_{0}, regen_hold_ms_{0};
  bool alert_ok_{false};
  uint32_t last_alert_check_ms_{0};

  // state
  std::atomic<uint32_t> last_tick_us_{0};
  volatile bool deadman_tripped_{false};
  volatile uint32_t deadman_gap_us_{0};
  volatile bool flt_edge_{false}, magnet_edge_{false};
  volatile uint32_t flt_edge_us_{0};
  bool awake_{false};
  uint32_t awake_us_{0};
  uint32_t awake_ms_{0}, stopped_ms_{0}, last_tick_ms_{0}, last_api_ms_{0}, started_moving_ms_{0};
  float full_v_{18.0f}, scale_{0.7f};
  float duty_{0}, motor_cap_{100.0f}, lights_scale_{1.0f};
  bool latched_{false}, latched_hard_{false}, hold_{false};
  Severity latched_level_{NORMAL};
  uint8_t stop_code_{STOP_NONE};
  std::string last_reason_, boot_note_;
  const char *list_note_{nullptr};
  bool boot_note_active_{false};
  bool sync_due_{false};
  uint32_t last_sync_ms_{0};

  Roster roster_{}, pending_del_{};
  uint32_t del_at_ms_{0};
  Pending pending_{};
  std::array<Orphan, 4> orphans_{};
  uint32_t orphan_releases_{0};
  bool peers_ok_{false};
  std::array<Car, MAX_CARS> cars_{};
  PairMode pair_mode_{PAIR_NONE};
  uint32_t pair_until_ms_{0};
  uint8_t known_[MAX_CARS][6]{};
  uint8_t known_n_{0};
  std::string names_[MAX_CARS];
  uint8_t names_n_{0};
  bool known_bad_{false}, auto_pair_{false};
  std::string pair_note_;
  uint32_t update_note_ms_{0};  // "told to turn Wi-Fi on for 10 min" is shown for 10 min
  uint32_t tags_rx_{0}, dup_rx_{0}, send_fails_{0};
  uint32_t last_lead_tag_{0}, last_lead_seen_ms_{0}, last_lead_tag_ms_{0};
  float lead_interval_s_{NAN}, lap_s_{NAN};
  uint32_t lap_from_ms_{0};

  uint8_t lamps_{0};
  bool end_lights_{false};
  uint8_t end_level_{255};
  uint8_t rgb_[3]{0, 0, 0};
  uint16_t lights_ver_{1};
  bool running_told_{false};  // what the cars were told last: the train is running
  uint8_t loco_mac_[6]{0, 0, 0, 0, 0, 0};
  bool loco_valid_{false}, loco_due_{false};
  uint8_t headlight_{255}, cab_light_{0};
  uint16_t loco_ver_{1};
  uint32_t loco_last_ms_{0};
  LocoBeat loco_beat_{{}, LOCO_NO_READING, LOCO_NO_READING, LOCO_NO_READING};

  SendLimiter limiter_{20.0f, 20.0f};
  SendLimiter urgent_limiter_{40.0f, 40.0f};
  ChargerWatch charger_;  // on the charger? (from the pack current)
};

}  // namespace train
