// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// ============================================
// GARDEN TRAIN: the radio messages between the Car boards and the Main board (the "brain")
// ============================================
// The boards talk directly to each other with ESP-NOW, without a router, on Wi-Fi channel 11. One message = one frame.
// Every message starts with the same 4 bytes: 'G' 'T' version type.
//
// Rules that keep the radio reliable and quiet:
//   - routine messages go to one board, not to everyone;
//   - a tag report carries a number and the time since the tag was seen, and is sent again until it is confirmed;
//   - every car sends a heartbeat about every 2 s, with a little randomness so they don't all send at once;
//   - hard limits: 20 messages a second per board (plus 40 urgent ones on the brain), and a car goes quiet when it has
//     had no brain for 10 s.
//
// VERSION RULE: never raise PROTO_VERSION. A brain and its cars only talk while the version matches exactly, and an
// update may reach one car before the others. New fields go at the END of a message: check_frame() accepts longer
// frames than it needs, so an older car or brain simply ignores them.
#pragma once

#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>

namespace train {

static constexpr uint8_t MAGIC0 = 'G';
static constexpr uint8_t MAGIC1 = 'T';
static constexpr uint8_t PROTO_VERSION = 1;     // never bump: see the rule above
static constexpr uint8_t MAX_CARS = 8;          // ESP-NOW allows 20 peers; one brain + its own cars only

enum MsgType : uint8_t {
  MSG_HELLO = 1,      // car -> broadcast: "I am a car" (unpaired, or its brain silent for a minute)
  MSG_WELCOME = 2,    // brain -> car: "I am your brain; you are car <index> of <count> in train <train>"
  MSG_HEARTBEAT = 3,  // car -> brain, every 2 s +- 0.3 s
  MSG_TAG = 4,        // car -> brain: a tag its reader saw (resent until MSG_TAG_ACK)
  MSG_TAG_ACK = 5,    // brain -> car
  MSG_LIGHTS = 6,     // brain -> car: what every lamp channel and the strip should show
  MSG_RELEASE = 7,    // brain -> car: "Forget all cars" was pressed: forget me, you are unpaired now
  MSG_UPDATE = 8,     // brain -> car: turn your Wi-Fi on for an update (older cars ignore it)
};

#pragma pack(push, 1)
struct Header {
  uint8_t m0, m1, ver, type;
};

struct Hello {
  Header h;
  uint32_t uptime_s;
  uint16_t boot_id;      // random, new at every car boot (never 0)
  uint8_t paired;        // 1 = this car already belongs to a brain: other brains must never take it
};

struct Welcome {
  Header h;
  uint8_t train;      // train number (brain substitution)
  uint8_t index;      // 0 = front car (front reader); the car paired with "Pair last car" = rear reader
  uint8_t count;
};

struct Heartbeat {
  Header h;
  uint16_t seq;
  uint16_t carline_mv;   // car line voltage seen by this car (D0 divider, after the reverse diode: reads ~0.4 V low)
  uint16_t lights_ver;   // last MSG_LIGHTS version applied; the brain resends when it differs
  uint16_t send_fails;   // sends the radio could not deliver since boot
  uint16_t tags_dropped; // tag reports given up after 10 s without an ack
  uint32_t uptime_s;
  uint32_t tags_read;    // tags read since boot
  uint16_t boot_id;      // as in Hello: a change tells the brain the car restarted (its tag seq starts again at 1)
  uint16_t lights_ma;    // the car's own estimate of its lamp + strip current after its 5 V budget cap
};

// The locomotive board's heartbeat: a normal one plus its readings. Its OWN struct on purpose: making Heartbeat longer
// would make a new brain refuse the shorter heartbeats of cars that are not updated yet.
struct LocoBeat {
  Heartbeat b;
  int16_t air_c10;       // air inside the loco, 0.1 °C; LOCO_NO_READING = no sensor
  int16_t air_rh10;      // 0.1 % humidity; LOCO_NO_READING = no sensor
  int16_t chip_c10;      // the board's own chip, 0.1 °C
};

struct Tag {
  Header h;
  uint16_t seq;
  uint32_t tag;          // tag number as the rdm6300 parser gives it
  uint32_t age_us;       // time since the tag came in range (TIR edge), measured just before this send
  uint16_t read_ms;      // TIR rise to the full ID (how long the read took)
  uint16_t boot_id;
};

struct TagAck {
  Header h;
  uint16_t seq;
};

struct Lights {
  Header h;
  uint16_t ver;
  uint8_t lamp[16];      // PCA9685 channels 0-15 (J2 lamps 1-16), 0-255, already gamma-corrected by the brain
  uint8_t strip_level;   // plain single-colour strip on Q1, 0-255 linear (the car applies gamma)
  uint8_t rgb[3];        // addressable strip colour, 0-255 linear (the car's light applies gamma)
  uint8_t strip_on;      // 0 = strip off (addressable: black)
  // Added later, so at the END (version rule). 1 = a READER car (front / last): lamps and the plain strip only fully
  // on or fully off, never dimmed, because the dimming can reach the tag reader's supply. The brain already sends lamp
  // values of 0 or 255 to these cars.
  uint8_t no_pwm;
};

// What the brain sends since January 2027: the lights plus "the train is running". Its OWN struct, like LocoBeat: making
// Lights longer would make an updated car refuse the shorter message of a brain that is not updated yet.
struct LightsRun {
  Lights l;
  uint8_t running;       // 1 = Run is on: the boards' own small LEDs stay dark
};

struct Release {
  Header h;
};

struct Update {
  Header h;
};
#pragma pack(pop)

static constexpr int16_t LOCO_NO_READING = INT16_MIN;

inline void fill_header(Header &h, MsgType t) {
  h.m0 = MAGIC0;
  h.m1 = MAGIC1;
  h.ver = PROTO_VERSION;
  h.type = t;
}

// Returns the message type, or 0 when the frame is not ours / wrong version / too short for its type.
inline uint8_t check_frame(const uint8_t *data, uint16_t size) {
  if (size < sizeof(Header)) return 0;
  const Header *h = reinterpret_cast<const Header *>(data);
  if (h->m0 != MAGIC0 || h->m1 != MAGIC1 || h->ver != PROTO_VERSION) return 0;
  size_t need = 0;
  switch (h->type) {
    case MSG_HELLO: need = sizeof(Hello); break;
    case MSG_WELCOME: need = sizeof(Welcome); break;
    case MSG_HEARTBEAT: need = sizeof(Heartbeat); break;
    case MSG_TAG: need = sizeof(Tag); break;
    case MSG_TAG_ACK: need = sizeof(TagAck); break;
    case MSG_LIGHTS: need = sizeof(Lights); break;
    case MSG_RELEASE: need = sizeof(Release); break;
    case MSG_UPDATE: need = sizeof(Update); break;
    default: return 0;
  }
  return size >= need ? h->type : 0;
}

inline std::string mac_str(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return b;
}

inline bool mac_valid(const uint8_t *m) {
  static const uint8_t zero[6] = {0, 0, 0, 0, 0, 0};
  static const uint8_t ff[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  return memcmp(m, zero, 6) != 0 && memcmp(m, ff, 6) != 0;
}

// Hard send limit (a "token bucket", default 20 messages a second, burst 20). Every radio send asks first.
class SendLimiter {
 public:
  explicit SendLimiter(float rate_per_s = 20.0f, float burst = 20.0f)
      : rate_per_s_(rate_per_s), burst_(burst), tokens_(burst) {}
  bool allow(uint32_t now_ms) {
    uint32_t dt = now_ms - last_ms_;
    last_ms_ = now_ms;
    tokens_ += dt * rate_per_s_ / 1000.0f;
    if (tokens_ > burst_) tokens_ = burst_;
    if (tokens_ < 1.0f) {
      refused_++;
      return false;
    }
    tokens_ -= 1.0f;
    return true;
  }
  uint32_t refused() const { return refused_; }

 private:
  float rate_per_s_;
  float burst_;
  float tokens_;
  uint32_t last_ms_{0};
  uint32_t refused_{0};
};

}  // namespace train
