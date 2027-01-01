// SPDX-FileCopyrightText: 2026 Verstreubulator
// SPDX-License-Identifier: GPL-3.0-or-later
// The three program fixes of 31 Dec 2026: motor sensor silent, typing errors in the two lists
#include "sim_brain_part.h"
int main() {
  {
    Sim s;
    s.b.set_throttle(60);
    s.run.turn_on();
    s.go(60);
    bool ok = s.code() == 0;
    s.nomotor = true;
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("motor sensor goes silent while driving", ok && t > 9 && t < 12 && s.code() == 8, "after %.1f s, code %d", t,
        s.code());
  }
  {
    Sim s;
    s.nomotor = true;
    s.b.motor_v_ms_ = s.b.motor_i_ms_ = 0;
    s.go(20);
    s.run.turn_on();
    double t = s.until([&] { return s.code() != 0; }, 60);
    say("motor sensor dead from the start, Run pressed", t >= 0 && t < 1 && s.code() == 8 && s.odo < 0.1,
        "after %.1f s, code %d, %.2f ft", t, s.code(), s.odo);
  }
  {
    Sim s;
    s.go(600);
    say("10 min parked, all sensors fine", s.code() == 0, "code %d", s.code());
    s.run.turn_on();
    s.go(60);
    say("then driving", s.code() == 0 && s.odo > 20, "code %d, %.0f ft", s.code(), s.odo);
  }
  const char *G = "5660035:0,5610768:2.6,5610773:8.2,5586368:11.2";
  struct L {
    const char *t;
    float lap;
    bool ok;
  };
  for (L l : {L{G, 22.4, true}, L{"", 0, true}, L{"5660035:0,5610768;2.6,5610773:8.2", 22.4, false},
              L{"5660035:0,5610768:2.6,", 22.4, true}, L{"5660035:0,5610768:2.6,5610773:2.1", 22.4, false},
              L{"5660035:0,5610768:22.5", 22.4, false}, L{"5660035:0,5610768:2.6,5660035:5", 22.4, false}, L{"5660035:0,5610768:2.6x", 22.4, false},
              L{" 5660035 : 0 , 5610768 : 2.6 ", 22.4, true}, L{G, 0, false}}) {
    Sim s;
    s.b.list_note_ = nullptr;
    s.b.set_track(l.t, l.lap);
    s.go(1);
    say((std::string("cards \"") + std::string(l.t).substr(0, 34) + "\"").c_str(),
        (s.b.list_note_ == nullptr) == l.ok && (l.ok || !s.b.derail_ready_()), "%s",
        s.b.list_note_ ? s.b.last_reason_.c_str() : "accepted");
  }
  for (L l : {L{"30:40.4,40:26.2,50:20.4,60:16.3,70:13.2,80:11.3,90:9.9,100:8.9", 0, true}, L{"", 0, true},
              L{"10:1,20:2,30:3,40:4,50:5,60:6,70:7,80:8,90:9", 0, false}, L{"30:40.4,40;26", 0, false},
              L{"50:20,40:26", 0, false}}) {
    Sim s;
    s.b.list_note_ = nullptr;
    s.b.set_lap_times(l.t);
    s.go(1);
    say((std::string("lap times \"") + std::string(l.t).substr(0, 30) + "\"").c_str(),
        (s.b.list_note_ == nullptr) == l.ok, "%s", s.b.list_note_ ? s.b.last_reason_.c_str() : "accepted");
  }
  printf("%d failed\n", bad);
  return bad;
}
