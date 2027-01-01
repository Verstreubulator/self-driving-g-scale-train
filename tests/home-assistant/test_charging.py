# SPDX-FileCopyrightText: 2026 Verstreubulator
# SPDX-License-Identifier: GPL-3.0-or-later
"""Train 25 charging rules in a real Home Assistant core, with a simulated train, cable and plug."""
import asyncio, os, datetime as dt, pytest, yaml
from homeassistant.setup import async_setup_component
from homeassistant.util import dt as dt_util
from homeassistant.util.unit_system import US_CUSTOMARY_SYSTEM
from pytest_homeassistant.common import async_fire_time_changed
FILE = os.environ.get("RULES", os.path.join(os.path.dirname(__file__), "../../home-assistant/packages/train_charging.yaml")); PLUG = "switch.train_charger"
B = "input_boolean.train25_"

async def settle():
    for _ in range(60): await asyncio.sleep(0)       # let the rules run, but don't wait for their delays

class Sim:
    """The train as Home Assistant sees it."""
    def __init__(s, hass, freezer):
        s.h, s.f = hass, freezer
        s.cable, s.lights, s.v, s.t, s.duty, s.run, s.on = True, False, 24.3, 70.0, 0.0, False, True
        s.charge_a, s.ignore_off, s.relay_stuck, s.notes, s.checks, s.charger_on = -0.9, 0, False, [], 0, False
        s.big_lights = False; s.plug_dead = False
    def st(s, e): x = s.h.states.get(e); return x.state if x else None
    def put(s, e, v, c=None): s.h.states.async_set(e, str(v), context=c)
    def push(s):
        plug = s.st(PLUG) == "on" or s.relay_stuck
        if not s.on:
            for e in ("sensor.train25_pack_voltage", "sensor.train25_pack_current", "sensor.train25_pack_temperature",
                      "binary_sensor.train25_on_charger", "switch.train25_run", "sensor.train25_motor_duty", "switch.train25_all_lights"): s.put(e, "unavailable")
            return
        lit = s.st("switch.train25_all_lights") == "on"; load = 0.16 + (0.9 if lit else 0) + s.duty / 100
        amps = ((0.1 if lit and s.big_lights else s.charge_a) if plug and s.cable else load)
        s.put("sensor.train25_pack_voltage", round(s.v, 3)); s.put("sensor.train25_pack_current", round(amps, 3))
        s.put("sensor.train25_pack_temperature", s.t if s.t is not None else "unknown")
        if s.duty == 0: s.put("binary_sensor.train25_on_charger", "on" if amps < 0.012 else "off")
        s.put("sensor.train25_motor_duty", s.duty)
    async def go(s, seconds, step=5):
        for _ in range(int(seconds / step)):
            s.f.tick(step); s.push(); async_fire_time_changed(s.h, dt_util.utcnow()); await settle()
    async def setup(s, plug="off", keep=False, booleans=(), started_min_ago=None):
        h = s.h; h.config.units = US_CUSTOMARY_SYSTEM; await h.config.async_set_time_zone("America/Denver")
        for e, v in ((PLUG, plug), ("switch.train25_run", "off"), ("switch.train25_demo", "off"), ("switch.train25_all_lights", "on" if s.lights else "off"),
                     ("switch.train25_stop_at_charging_point", "off"), ("switch.train25_stop_at_maintenance_point", "off"),
                     ("sensor.train25_status", "ready")): s.put(e, v)
        async def on(c):
            for e in c.data["entity_id"]:
                if e == PLUG and s.plug_dead: continue
                if s.st(e) != "on": s.put(e, "on", c.context)
                if e == "switch.train25_run": s.run = True
        async def off(c):
            for e in c.data["entity_id"]:
                if e == PLUG and s.ignore_off > 0: s.ignore_off -= 1; continue
                if s.st(e) != "off": s.put(e, "off", c.context)
                if e == "switch.train25_run": s.run = False
        s.scene = None; s.scene_on = 0
        async def create(c): assert len(c.data["snapshot_entities"]) == 5; s.scene = s.st("switch.train25_all_lights")
        async def scene_on(c): s.scene_on += 1; s.put("switch.train25_all_lights", s.scene, c.context)
        h.services.async_register("scene", "create", create); h.services.async_register("scene", "turn_on", scene_on)
        h.services.async_register("switch", "turn_on", on); h.services.async_register("switch", "turn_off", off)
        for d in ("homeassistant", "persistent_notification"): assert await async_setup_component(h, d, {})
        from homeassistant.components import persistent_notification as pn
        pn.async_register_callback(h, lambda kind, n: [s.notes.append((str(kind), i)) for i in n if "added" in str(kind).lower() or "updated" in str(kind).lower()])
        cfg = yaml.safe_load(open(FILE, encoding="utf-8"))
        for d in ("input_boolean", "input_datetime", "input_text"):
            c = cfg[d]
            if d == "input_boolean":
                for k, v in (("train25_keep_ready", keep), *booleans): c[k]["initial"] = v
            if d == "input_datetime" and started_min_ago is not None:
                c["train25_charge_started"]["initial"] = (dt_util.now() - dt.timedelta(minutes=started_min_ago)).strftime("%Y-%m-%d %H:%M:%S")
            assert await async_setup_component(h, d, {d: c})
        s.push()
        assert await async_setup_component(h, "template", {"template": cfg["template"]})
        assert await async_setup_component(h, "automation", {"automation": cfg["automation"]})
        await settle()
        assert len(h.states.async_entity_ids("automation")) == len(cfg["automation"])
    async def restart(s, plug="off", **k):
        """Home Assistant starts: remembered helpers (k), train and plug still unavailable, then they come back."""
        from homeassistant.core import CoreState
        s.h.set_state(CoreState.starting); s.on = False; await s.setup(plug="unavailable", **k)
        s.h.set_state(CoreState.running); s.h.bus.async_fire("homeassistant_started"); await settle(); await s.go(20)
        s.put(PLUG, plug); await s.go(5); s.on = True; s.put("switch.train25_run", "off"); s.put("switch.train25_all_lights", "off"); await s.go(5)
    def hand(s, e, v): s.put(e, v)                    # a person: a context without a parent
    def why(s): return (s.st("input_datetime.train25_charge_started"), str(dt_util.now())[:19], s.st(PLUG), s.st("input_text.train25_charge_last_stop"), s.notes, s.st("sensor.train25_charge_status"))
    def note(s, i): return sum(1 for _, x in s.notes if x == i)

@pytest.fixture
def expected_lingering_timers(): return True

@pytest.fixture
def sim(hass, freezer):
    freezer.move_to("2026-12-26 20:00:01+00:00"); return Sim(hass, freezer)

async def warm(s): await s.go(1900, 20)

async def test_normal_topup(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(240)
    assert s.st(PLUG) == "on", s.why()
    await s.go(1500, 10); assert s.st(PLUG) == "on", s.why(); assert s.st("binary_sensor.train25_charging") == "on"
    s.v = 24.6; s.charge_a = -0.06; await s.go(300)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "on"; assert "topped up" in s.st("input_text.train25_charge_last_stop"); assert not s.notes

async def test_low_battery_after_own_stop(sim):
    s = sim; s.cable = False; await s.setup(); await warm(s); s.hand("switch.train25_run", "on"); s.duty = 60; s.v = 21; await s.go(900, 10)
    assert not s.notes                                # driving: no message
    s.v = 19.7; s.duty = 0; await s.go(900, 10)      # the train stopped its motor; Run stays on
    assert s.note("train25_low_battery") >= 1

async def test_low_battery_parked(sim):
    s = sim; s.cable = False; await s.setup(); await warm(s); s.v = 21.9; await s.go(1200, 10); assert s.note("train25_low_battery") == 1
    s.v = 20.4; await s.go(600, 10); assert s.note("train25_low_battery") == 2

async def test_hot_off_command_lost(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.ignore_off = 1; s.t = 105; await s.go(200)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"; assert s.note("train25_charge_fault") == 1

async def test_already_hot_switched_on_by_hand(sim):
    s = sim; s.t = 106; await s.setup(); await warm(s); s.hand(PLUG, "on"); await s.go(130); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"

async def test_after_fault_hand_on_keeps_charging(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(400)
    assert s.st(B + "charge_fault") == "on"; assert s.st(PLUG) == "off", s.why()
    s.cable = True; await s.go(60); s.hand(PLUG, "on"); await s.go(1200, 10); s.charge_a = -0.05; s.v = 24.6; await s.go(300); assert s.st(PLUG) == "off", s.why()
    s.charge_a = -0.9; s.v = 23.9; await s.go(700, 10); assert s.st(PLUG) == "on", s.why()

@pytest.mark.parametrize("lights", [False, True])
async def test_unplug_while_charging(sim, lights):
    s = sim; s.lights = lights; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(1500, 5); assert s.st(PLUG) == "on", s.why()
    s.cable = False; await s.go(90)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "off"; assert s.st(B + "look_for_cable") == "on"; assert not s.notes
    assert s.st(B + "cable_maybe_in") == ("on" if lights else "off")

async def test_run_cable_in_and_out(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.hand("switch.train25_run", "on"); await s.go(40)
    assert s.st("switch.train25_run") == "off"; assert s.st(PLUG) == "off", s.why(); assert s.note("train25_keep_ready_run") == 1; assert s.st(B + "keep_ready") == "on"
    s.cable = False; await s.go(30); s.hand("switch.train25_run", "on"); await s.go(10); assert s.st("switch.train25_run") == "off"
    await s.go(30); assert s.st("switch.train25_run") == "on"; assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "off"; assert s.st(B + "look_for_cable") == "on"

async def test_run_pressed_twice(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.hand("switch.train25_run", "on"); await s.go(6, 2); assert s.st("switch.train25_run") == "off"
    s.hand("switch.train25_run", "on"); await s.go(2, 1); assert s.st("switch.train25_run") == "off"
    await s.go(40, 2); assert s.st("switch.train25_run") == "on"

async def test_ha_restarts_while_current_is_already_small(sim):
    s = sim; s.charge_a = -0.05; s.v = 24.6; await s.setup(plug="on", keep=True, booleans=[("train25_charge_seen", True)], started_min_ago=90)
    await s.go(400); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "off"

async def test_full_battery_switched_on_by_hand(sim):
    s = sim; s.v = 24.6; s.charge_a = -0.02; await s.setup(); await warm(s); s.hand(PLUG, "on"); await s.go(400)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "off"; assert s.st(B + "keep_ready") == "on"; assert not s.notes

async def test_cable_out_is_still_a_fault(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(400); assert s.st(PLUG) == "off", s.why(); assert s.note("train25_charge_fault") == 1

async def test_plug_never_obeys(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.ignore_off = 999; s.t = 105; await s.go(900)
    assert s.note("train25_charge_fault") == 1; assert s.note("train25_charger_stuck") == 1
    s.ignore_off = 0; await s.go(200); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charger_stuck") == "off"

async def test_relay_stuck_closed(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); s.relay_stuck = True; s.charge_a = -0.05; s.v = 24.6; await s.go(900, 10)
    assert s.st(PLUG) == "off", s.why(); assert s.note("train25_charger_stuck") == 1

async def test_look_for_cable(sim):
    s = sim; s.v = 23.8; s.cable = False; await s.setup(booleans=[("train25_look_for_cable", True)]); await warm(s); await s.go(1000)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "off"; assert s.st(B + "look_for_cable") == "on"; assert not s.notes
    s.cable = True; await s.go(1000); assert s.st(PLUG) == "on", s.why(); assert s.st(B + "keep_ready") == "on"

async def test_cold(sim):
    s = sim; s.t = 35; await s.setup(); await warm(s); s.hand(PLUG, "on"); await s.go(260); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "off"
    s.v = 23.5; s.t = 44; await s.go(1500, 10); assert s.st(PLUG) == "off", s.why(); await s.go(1200, 10); assert s.st(PLUG) == "on", s.why()

async def test_never_starts_cold_or_deeply_empty(sim):
    s = sim; s.t = 42; s.v = 23.0; await s.setup(keep=True); await s.go(4000, 20); assert s.st(PLUG) == "off", s.why(); s.t = 60; s.v = 17.5; await s.go(4000, 20); assert s.st(PLUG) == "off", s.why()

async def test_train_goes_silent(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.on = False; await s.go(200); assert s.st(PLUG) == "off", s.why()
    await s.go(1200, 10); assert s.st(B + "keep_ready") == "off"; assert s.st(B + "look_for_cable") == "on"

async def test_silent_and_off_lost(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.on = False; s.ignore_off = 2; await s.go(400); assert s.st(PLUG) == "off", s.why()

async def test_four_hours(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(14300, 20); assert s.st(PLUG) == "on", s.st("input_text.train25_charge_last_stop"); await s.go(400, 10)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"; await s.go(120); assert s.st(B + "keep_ready") == "on"

async def test_too_high_voltage(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.v = 24.78; await s.go(90); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"

async def test_person_off_is_respected(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.hand(PLUG, "off"); await s.go(3000, 10)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "off"; assert s.st(B + "look_for_cable") == "off"


# ---- Home Assistant restarts in the middle of something ----
CH = [("train25_charge_seen", True), ("train25_cable_maybe_in", True)]
async def test_restart_while_charging(sim):
    s = sim; s.v = 23.9; await s.restart(plug="on", keep=True, booleans=CH, started_min_ago=30)
    await s.go(900, 10); assert s.st(PLUG) == "on", s.why(); assert s.st(B + "keep_ready") == "on"
    s.v = 24.6; s.charge_a = -0.05; await s.go(300); assert s.st(PLUG) == "off", s.why(); assert "topped up" in s.st("input_text.train25_charge_last_stop"); assert not s.notes

async def test_restart_keeps_the_4_hours(sim):
    s = sim; await s.restart(plug="on", keep=True, booleans=CH, started_min_ago=236); await s.go(400)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"

async def test_restart_keeps_the_fault_and_tells_again(sim):
    s = sim; s.v = 23.5; await s.restart(keep=True, booleans=[("train25_charge_fault", True)]); await s.go(3000, 20)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "on"; assert s.st(B + "keep_ready") == "on"; assert s.note("train25_charge_fault") == 1

async def test_restart_with_a_stuck_plug_tells_again(sim):
    assert yaml.safe_load(open(FILE, encoding="utf-8"))["input_boolean"]["train25_charger_stuck"].get("initial") is False
    s = sim; s.ignore_off = 999; await s.restart(plug="on", keep=True, booleans=[*CH, ("train25_charge_fault", True)], started_min_ago=60); await s.go(300); assert s.note("train25_charger_stuck") == 1

async def test_restart_during_the_cable_check(sim):
    s = sim; s.cable = False; await s.restart(plug="on", keep=True, booleans=[("train25_cable_maybe_in", True)], started_min_ago=0); await s.go(400)
    assert s.st(PLUG) == "off", s.why(); s.hand("switch.train25_run", "on"); await s.go(45); assert s.st("switch.train25_run") == "on", s.why(); assert s.st(PLUG) == "off"

async def test_reload_during_the_cable_check(sim):
    s = sim; s.cable = False; await s.setup(booleans=[("train25_start_pending", True)]); s.h.bus.async_fire("automation_reloaded"); await s.go(5)
    s.hand("switch.train25_run", "on"); await s.go(10); assert s.st("switch.train25_run") == "on"

async def test_restart_never_drives_off_with_the_cable_in(sim):
    s = sim; await s.restart(booleans=[("train25_cable_maybe_in", True)]); s.hand("switch.train25_run", "on"); await s.go(40)
    assert s.st("switch.train25_run") == "off"; assert s.note("train25_keep_ready_run") == 1

async def test_restart_with_a_low_battery(sim):
    s = sim; s.cable = False; s.v = 21.5; await s.restart(); await s.go(900, 10); assert s.note("train25_low_battery") >= 1

async def test_low_battery_is_told_again_after_a_reload_though_the_rule_has_spoken_before(sim):
    s = sim; s.cable = False; s.v = 23.0; await s.setup(); await s.go(60); s.v = 21.5; await s.go(900, 10); n = s.note("train25_low_battery"); assert n >= 1, s.why()
    s.h.bus.async_fire("automation_reloaded"); await s.go(500, 5); assert s.note("train25_low_battery") == n + 1, s.why()

async def test_low_battery_is_not_told_twice_when_it_has_just_spoken(sim):
    s = sim; s.cable = False; s.v = 23.0; await s.setup(); await s.go(60); s.v = 21.5; await s.go(480, 10); s.h.bus.async_fire("automation_reloaded"); await s.go(600, 10); assert s.note("train25_low_battery") == 1, s.why()

async def test_restart_with_a_cold_battery_on_the_charger(sim):
    s = sim; s.t = 38; await s.restart(plug="on", keep=True, booleans=CH, started_min_ago=20); await s.go(300)
    assert s.st(PLUG) == "off", s.why(); assert s.st(B + "charge_fault") == "off"; assert s.st(B + "keep_ready") == "on"

async def test_restart_then_charges_when_needed(sim):
    s = sim; s.v = 23.5; await s.restart(keep=True); await s.go(1500, 10); assert s.st(PLUG) == "off"       # 30 min warm-up counts again
    await s.go(1200, 10); assert s.st(PLUG) == "on", s.why()

async def test_message_at_once_when_the_train_stops_itself(sim):
    s = sim; s.cable = False; await s.setup(); s.put("sensor.train25_stop_code", "0.0"); await warm(s); s.hand("switch.train25_run", "on"); s.duty = 60; s.v = 21; await s.go(300, 10); assert not s.notes
    s.v = 19.7; s.duty = 5; s.put("sensor.train25_stop_code", "6.0"); await s.go(10); assert s.note("train25_low_battery") == 1

async def test_other_stops_send_no_low_battery_message(sim):
    s = sim; s.cable = False; await s.setup(); s.put("sensor.train25_stop_code", "0.0"); await warm(s); s.put("sensor.train25_stop_code", "12.0"); await s.go(700); assert not s.notes


# ---- second review, 26 Dec 2026 ----
RUN = "switch.train25_run"; LIGHTS = "switch.train25_all_lights"
async def press(s, seconds=45): s.hand(RUN, "on"); await s.go(seconds)

async def test_many_lights_hide_the_charger(sim):
    s = sim; s.big_lights = True; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); s.hand(LIGHTS, "on"); await s.go(60); assert s.st(PLUG) == "off"
    await press(s); assert s.st(RUN) == "off", s.why(); assert s.note("train25_keep_ready_run") == 1; assert s.st(LIGHTS) == "on"
    s.cable = False; await s.go(60); await press(s); assert s.st(RUN) == "on", s.why(); assert s.st(LIGHTS) == "on"

async def test_many_lights_and_a_cable_look(sim):
    s = sim; s.big_lights = True; s.v = 23.5; s.lights = True; await s.setup(booleans=[("train25_look_for_cable", True), ("train25_cable_maybe_in", True)]); await warm(s); await s.go(1800, 10)
    assert s.st(B + "cable_maybe_in") == "on"; await press(s); assert s.st(RUN) == "off", s.why()

@pytest.mark.parametrize("why", ["dead", "no switch-on"])
async def test_plug_does_not_answer_before_run(sim, why):
    s = sim; await s.setup(keep=True); await warm(s); s.plug_dead = True
    if why == "dead": s.hand(PLUG, "unavailable")
    await press(s); assert s.st(RUN) == "off", s.why(); assert s.note("train25_keep_ready_run") == 1; assert s.st(B + "cable_ask") == "on"
    s.cable = False; await press(s, 10); assert s.st(RUN) == "on", s.why()

@pytest.mark.parametrize("t", [38, 105])
async def test_no_check_with_a_cold_or_hot_battery(sim, t):
    s = sim; s.t = t; s.cable = False; await s.setup(keep=True); await s.go(60); ons = []
    s.h.bus.async_listen("state_changed", lambda e: ons.append(1) if e.data["entity_id"] == PLUG and e.data["new_state"].state == "on" else None)
    await press(s, 30); assert s.st(RUN) == "off"; assert not ons; await press(s, 10); assert s.st(RUN) == "on", s.why(); assert not ons

async def test_asked_long_ago_is_not_a_yes(sim):
    s = sim; s.t = 38; await s.setup(keep=True); await s.go(60); await press(s, 30); await s.go(200); await press(s, 30); assert s.st(RUN) == "off"

async def test_locked_stays_locked_when_run_is_pressed(sim):
    s = sim; s.v = 23.5; await s.setup(keep=True, booleans=[("train25_charge_fault", True), ("train25_cable_maybe_in", True)]); await warm(s); await press(s, 60)
    assert s.st(RUN) == "off"; assert s.st(PLUG) == "off"; assert s.st(B + "charge_fault") == "on"

async def test_on_and_off_by_hand_right_after_a_fault(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.t = 105; await s.go(10); assert s.st(B + "charge_fault") == "on"
    s.t = 80; await s.go(5); s.hand(PLUG, "on"); await s.go(5); s.hand(PLUG, "off"); await s.go(1500, 10); assert s.st(PLUG) == "off", s.why(); assert s.st(B + "keep_ready") == "off"

async def test_slow_plug_during_the_check_is_not_a_person(sim):
    s = sim; s.v = 24.3; await s.setup(booleans=[("train25_cable_maybe_in", True)]); await warm(s); s.plug_dead = True; s.hand(RUN, "on"); await s.go(8, 2); s.hand(PLUG, "on"); await s.go(4, 2)
    assert s.st(B + "keep_ready") == "off", s.why()

async def test_no_current_at_23_volts_is_not_full(sim):
    s = sim; s.v = 23.0; s.charge_a = 0.0; await s.setup(keep=True); await warm(s); await s.go(1000); assert s.st(PLUG) == "off"; assert s.note("train25_charge_fault") == 1, s.why()

@pytest.mark.parametrize("train", [True, False])
async def test_plug_lost_while_charging(sim, train):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); s.relay_stuck = True; s.hand(PLUG, "unavailable"); s.on = train; await s.go(400); assert s.note("train25_charger_stuck") == 1

async def test_plug_lost_but_charger_off(sim):
    s = sim; await s.setup(); await warm(s); s.hand(PLUG, "unavailable"); await s.go(400); assert not s.notes

async def test_stuck_plug_keeps_the_real_reason(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(600); s.ignore_off = 999; s.t = 105; await s.go(400); assert "104" in s.st("input_text.train25_charge_last_stop"), s.why()

async def test_stop_pressed_during_the_check(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.hand(LIGHTS, "on"); s.hand(RUN, "on"); await s.go(6, 2); await s.h.services.async_call("input_boolean", "turn_off", {"entity_id": B + "start_pending"}); await s.go(30)
    assert s.st(RUN) == "off"; assert s.st(PLUG) == "off"; assert s.st(LIGHTS) == "on"; assert s.st(B + "keep_ready") == "on"

async def test_demo_goes_on_after_the_check(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.hand("switch.train25_demo", "on"); s.hand(RUN, "on"); await s.go(3, 1); s.put("switch.train25_demo", "off"); await s.go(45); assert s.st("switch.train25_demo") == "on"

async def test_cable_in_after_no_current_lock_keeps_the_reason(sim):
    s = sim; s.v = 23.9; s.cable = False; await s.setup(keep=True); await warm(s); await s.go(900); assert s.st(B + "charge_fault") == "on"; s.cable = True; await press(s, 60)
    assert s.st(RUN) == "off"; assert s.st(PLUG) == "off"; assert s.st(B + "charge_fault") == "on"; assert "no charge current" in s.st("input_text.train25_charge_last_stop")

async def test_reload_in_the_middle_of_a_look(sim):
    s = sim; s.v = 23.5; s.cable = False; await s.restart(plug="on", booleans=[("train25_cable_maybe_in", True), ("train25_look_for_cable", True)], started_min_ago=0); await s.go(300)
    assert s.st(PLUG) == "off", s.why(); assert not s.notes; assert s.st(B + "charge_fault") == "off"; assert s.st(B + "look_for_cable") == "on"
    s.cable = True; await s.go(3000, 10); assert s.st(PLUG) == "on", s.why()

async def test_train_goes_silent_during_the_check(sim):
    s = sim; await s.setup(booleans=[("train25_cable_maybe_in", True)]); await warm(s); s.charge_a = 0.1; s.hand(RUN, "on"); await s.go(2, 1); s.on = False; await s.go(40)
    assert s.st(B + "cable_maybe_in") == "on", s.why(); s.on = True; s.charge_a = -0.9; s.put(LIGHTS, "off"); s.put(RUN, "off"); await s.go(130); await press(s); assert s.st(RUN) == "off"

async def test_unplugged_just_before_run(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); assert s.st(PLUG) == "on"; s.cable = False; await s.go(12, 2); await press(s, 45); assert s.st(RUN) == "on", s.why()

async def test_lights_come_back_as_they_were(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s); s.hand(LIGHTS, "on"); await press(s); assert s.st(RUN) == "on"; assert s.scene_on == 1; assert s.st(LIGHTS) == "on"
    s.hand(RUN, "off"); s.hand(LIGHTS, "off"); s.hand(B + "keep_ready", "on"); await s.go(5); await press(s); assert s.scene_on == 1

async def test_cancelled_check_keeps_the_no_current_lock(sim):
    s = sim; s.v = 23.9; s.cable = False; await s.setup(keep=True); await warm(s); await s.go(900); assert s.st(B + "charge_fault") == "on"; s.hand(RUN, "on"); await s.go(6, 2)
    await s.h.services.async_call("input_boolean", "turn_off", {"entity_id": B + "start_pending"}); await s.go(30); assert "no charge current" in s.st("input_text.train25_charge_last_stop"); await press(s); assert s.st(RUN) == "on", s.why()

async def test_cable_put_in_after_a_drive(sim):
    s = sim; s.cable = False; s.v = 24.3; await s.setup(); s.put(B + "look_for_cable", "on"); await s.go(60)
    s.cable = True; await s.go(10); s.hand("switch.train25_run", "on"); await s.go(40, 1)
    assert s.st("switch.train25_run") == "off"; assert s.st(PLUG) == "off", s.why(); assert any(n[1] == "train25_keep_ready_run" for n in s.notes)
    s.hand("switch.train25_run", "on"); await s.go(40, 1); assert s.st("switch.train25_run") == "off"       # pressed again: still refused
    s.cable = False; s.hand("switch.train25_run", "on"); await s.go(45, 1); assert s.st("switch.train25_run") == "on"

async def test_one_check_for_each_start(sim):
    s = sim; s.cable = False; await s.setup(); s.put(B + "look_for_cable", "on"); await s.go(20); ons = []
    s.h.bus.async_listen("state_changed", lambda e: ons.append(1) if e.data["entity_id"] == PLUG and e.data["new_state"].state == "on" and e.data["old_state"].state == "off" else None)
    s.hand("switch.train25_run", "on"); await s.go(90, 1); assert s.st("switch.train25_run") == "on"; assert len(ons) == 1, ons
    s.hand("switch.train25_run", "off"); await s.go(5, 1); s.hand("switch.train25_run", "on"); await s.go(60, 1); assert s.st("switch.train25_run") == "on"; assert len(ons) == 2, ons

async def test_auto_lights_come_on_as_run_is_pressed(sim):
    s = sim; s.cable = False; await s.setup(); s.put(B + "cable_maybe_in", "on"); await s.go(20)
    s.hand("switch.train25_run", "on"); await settle(); s.f.tick(0.5); async_fire_time_changed(s.h, dt_util.utcnow()); await settle()
    s.put("switch.train25_all_lights", "on"); await s.go(50, 1)
    assert s.st("switch.train25_run") == "on", s.notes; assert s.st("switch.train25_all_lights") == "on"

async def test_stop_pressed_right_away(sim):
    s = sim; s.cable = False; await s.setup(); s.put(B + "look_for_cable", "on"); await s.go(20)
    s.hand("switch.train25_run", "on"); await settle(); s.f.tick(0.5); async_fire_time_changed(s.h, dt_util.utcnow()); await settle()
    s.put(B + "start_pending", "off"); s.put("switch.train25_run", "off"); await s.go(60, 1); assert s.st("switch.train25_run") == "off"; assert s.st(PLUG) == "off"

# ---- audit of 30 Dec 2026: each of these must fail with the old rules and pass with the new ones
def last(s): return s.st("input_text.train25_charge_last_stop")
def plug_slow(s, seconds):
    """The plug takes some seconds until it reports "on" (Zigbee was busy)."""
    async def on(c):
        for e in c.data["entity_id"]:
            if e == PLUG:
                async def later(now, c=c): s.put(PLUG, "on", c.context)
                from homeassistant.helpers.event import async_call_later
                async_call_later(s.h, seconds, later)
            elif s.st(e) != "on": s.put(e, "on", c.context)
    s.h.services.async_register("switch", "turn_on", on)

async def test_new_look_not_when_hot(sim):
    s = sim; s.v = 23.8; s.t = 105; await s.setup(booleans=[("train25_look_for_cable", True)]); s.on_seen = False
    for _ in range(400):
        await s.go(10, 5); assert s.st(PLUG) == "off"

async def test_new_frozen_battery_readings(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); assert s.st(PLUG) == "on"
    s.push = lambda: None; await s.go(300); assert s.st(PLUG) == "off"; assert "no new battery readings" in last(s); await s.go(1500, 10); assert s.st(PLUG) == "off"
    del s.push; await s.go(1300, 10); assert s.st(PLUG) == "on"; assert s.st(B + "charge_fault") == "off"

async def test_new_slow_plug_is_not_cable_out(sim):
    s = sim; await s.setup(keep=True); await warm(s); plug_slow(s, 21); s.charge_a = 0.05
    s.hand("switch.train25_run", "on"); await s.go(60, 1); assert s.st("switch.train25_run") == "off"; assert s.st(B + "cable_ask") == "on"

async def test_new_slow_plug_while_looking(sim):
    s = sim; s.v = 23.8; s.charge_a = 0.05; plug = PLUG; await s.setup(booleans=[("train25_look_for_cable", True), ("train25_cable_maybe_in", True)]); plug_slow(s, 21); await warm(s); await s.go(1000, 1)
    assert s.st(B + "cable_maybe_in") == "on"

async def test_new_plug_on_while_ha_was_down(sim):
    s = sim; await s.setup(plug="on", keep=False, started_min_ago=30); s.h.bus.async_fire("homeassistant_start"); s.h.bus.async_fire("automation_reloaded"); await s.go(60); assert s.st(B + "cable_maybe_in") == "on"

async def test_new_plug_on_while_its_radio_was_down(sim):
    s = sim; await s.setup(); await s.go(60); s.put(PLUG, "unavailable"); await s.go(60); assert s.st(B + "cable_maybe_in") == "off"; s.hand(PLUG, "on"); await s.go(60); assert s.st(B + "cable_maybe_in") == "on"

async def test_new_stop_during_last_step_of_the_check(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await warm(s)
    real = s.h.services.async_services_internal()["switch"]["turn_off"].job.target
    async def off(c):
        await real(c)
        if PLUG in c.data["entity_id"] and s.st(B + "cable_maybe_in") == "on" and "cable out" in last(s): s.put(B + "start_pending", "off"); s.stopped = True
    s.h.services.async_register("switch", "turn_off", off); s.stopped = False
    s.hand("switch.train25_run", "on"); await s.go(60, 1); assert s.stopped; assert s.st("switch.train25_run") == "off"

async def test_new_solved_notifications_go(sim):
    s = sim; gone = []; await s.setup(keep=True)
    from homeassistant.components import persistent_notification as pn
    pn.async_register_callback(s.h, lambda kind, n: gone.extend(n) if "removed" in str(kind).lower() else None)
    await warm(s); s.v = 23.9; await s.go(600); s.ignore_off = 999; s.t = 105; await s.go(300); assert s.note("train25_charger_stuck") == 1
    s.ignore_off = 0; await s.go(200); assert "train25_charger_stuck" in gone; assert "train25_charge_fault" not in gone
    s.t = 70; s.hand(PLUG, "on"); await s.go(20); assert "train25_charge_fault" in gone

async def test_new_off_is_sent_again(sim):
    s = sim; await s.setup(keep=True); await warm(s); s.v = 23.9; await s.go(900); n = []
    real = s.h.services.async_services_internal()["switch"]["turn_off"].job.target
    async def off(c): n.append(1); s.relay_stuck = False; await real(c)
    s.relay_stuck = True; s.hand(PLUG, "off"); s.h.services.async_register("switch", "turn_off", off); await s.go(400); assert len(n) >= 1; assert s.st("binary_sensor.train25_on_charger") == "off"

async def test_new_disarm_after_restart(sim):
    s = sim; s.on = False
    s.h.states.async_set("sensor.train25_pack_voltage", "unavailable"); await s.setup(keep=True); await s.go(2400, 10); assert s.st(B + "keep_ready") == "off"

async def test_new_recovery_below_18_by_hand(sim):
    s = sim; s.v = 17.4; await s.setup(); await warm(s); s.hand(PLUG, "on"); await s.go(1200, 10); assert s.st(PLUG) == "on"; assert s.st(B + "charge_fault") == "off"

# ---- audit of 31 Dec 2026: each of these fails with the rules before it
async def test_keep_ready_on_and_off_by_hand_keeps_the_check(sim):
    s = sim; await s.setup(booleans=[("train25_look_for_cable", True)]); await s.go(60)      # after a drive; battery 24.3 V, so no charge starts
    s.hand(B + "keep_ready", "on"); await s.go(60); assert s.st(PLUG) == "off"; s.hand(B + "keep_ready", "off"); await s.go(60)
    s.hand("switch.train25_run", "on"); await s.go(60, 1); assert s.st("switch.train25_run") == "off"; assert s.note("train25_keep_ready_run") == 1

async def test_emergency_stop_during_the_check(sim):
    s = sim; s.cable = False; await s.setup(keep=True); await s.go(60); s.put("binary_sensor.train25_safety_stop", "off"); s.hand("switch.train25_run", "on"); await s.go(8, 1); assert s.st(PLUG) == "on"
    s.put("binary_sensor.train25_safety_stop", "on"); await s.go(3, 1); s.put("binary_sensor.train25_safety_stop", "off"); await s.go(60, 1)
    assert s.st("switch.train25_run") == "off"; assert s.st(PLUG) == "off"; assert s.st(B + "start_pending") == "off"

async def began(s, plug, **k):
    """Home Assistant starts while the train is already connected."""
    from homeassistant.core import CoreState
    s.h.set_state(CoreState.starting); await s.setup(plug=plug, **k); s.h.set_state(CoreState.running); s.h.bus.async_fire("homeassistant_started"); await settle()

async def test_restart_with_the_charger_on_and_its_plug_lost(sim):
    s = sim; s.relay_stuck = True; s.ignore_off = 999; await began(s, "unavailable", keep=True, started_min_ago=20, booleans=[("train25_cable_maybe_in", True)]); await s.go(900); assert s.note("train25_charger_stuck") == 1

async def test_restart_with_a_low_battery_and_the_train_already_there(sim):
    s = sim; s.cable = False; s.v = 21.5; await began(s, "off"); await s.go(1500, 10); assert s.note("train25_low_battery") == 1

async def test_restart_with_a_cold_low_battery(sim):
    s = sim; s.cable = False; s.v = 21.5; s.t = 38; await began(s, "off", keep=True); await s.go(1500, 10); assert s.note("train25_cold_low_battery") == 1; assert s.note("train25_low_battery") == 0

async def test_restart_with_nothing_wrong_says_nothing(sim):
    s = sim; await began(s, "off", keep=True); await s.go(1500, 10); assert not s.notes

async def test_low_battery_with_the_plug_pulled_out_of_the_wall(sim):
    s = sim; s.cable = False; await s.setup(plug="unavailable"); await s.go(600, 10); s.v = 21.9; await s.go(1200, 10); assert s.note("train25_low_battery") == 1

# ---- audit, 1 Jan 2027 ----
SAFE = "binary_sensor.train25_safety_stop"
def notes_removed(s):
    gone=[]
    from homeassistant.components import persistent_notification as pn
    pn.async_register_callback(s.h, lambda kind, n: gone.extend(n) if "removed" in str(kind).lower() else None)
    return gone
def text(s, i):
    return s.h.data["persistent_notification"][i]["message"] if i in s.h.data.get("persistent_notification",{}) else None

async def test_back_on_the_air_is_not_a_start(sim):
    """driving; train drops off HA 20 s, locks itself (Run stays on); comes back; person presses ONLY Resume"""
    s=sim; s.cable=False; await s.setup(); s.put(B+"look_for_cable","on"); s.put(SAFE,"off"); await s.go(60)
    s.put(RUN,"on"); await s.go(45,1); assert s.st(RUN)=="on"; s.duty=60; await s.go(60)
    s.on=False; s.put(SAFE,"unavailable"); await s.go(20); s.on=True; s.duty=0; s.put(SAFE,"on"); s.put(LIGHTS,"off"); s.put(RUN,"on"); await s.go(8,1)
    print("PENDING", s.st(B+"start_pending"), "RUN", s.st(RUN))
    s.put(RUN,"off"); s.put(SAFE,"off")      # Resume: unlocks, Run off
    await s.go(50,1); print("RUN AFTER RESUME ONLY:", s.st(RUN)); assert s.st(RUN)=="off"

async def test_short_dropout_while_driving(sim):
    s=sim; s.cable=False; await s.setup(); s.put(B+"look_for_cable","on"); s.put(SAFE,"off"); await s.go(60)
    s.put(RUN,"on"); await s.go(45,1); s.duty=60; await s.go(60); h=[]
    s.h.bus.async_listen("state_changed", lambda e: h.append(e.data["new_state"].state) if e.data["entity_id"]==RUN else None)
    s.on=False; await s.go(3,1); s.on=True; s.put(LIGHTS,"off"); s.put(RUN,"on"); await s.go(4,1); s.duty=0; await s.go(50,1); print("RUN HISTORY",h); assert h==["unavailable","on"]

async def test_stuck_note_goes_when_plug_is_back(sim):
    s=sim; await s.setup(keep=True); gone=notes_removed(s); await warm(s); s.v=23.9; await s.go(900); s.relay_stuck=True; s.hand(PLUG,"unavailable"); await s.go(400); assert s.note("train25_charger_stuck")==1
    s.relay_stuck=False; s.put(PLUG,"on"); await s.go(200); s.v=24.6; s.charge_a=-0.05; await s.go(900); assert s.st(PLUG)=="off"; await s.go(600); print("GONE",gone); assert "train25_charger_stuck" in gone

async def test_charger_on_with_the_train_off(sim):
    s=sim; await s.setup(); s.on=False; await s.go(300); s.hand(PLUG,"on"); await s.go(300); print("TEXT",s.st("input_text.train25_charge_last_stop"), text(s,"train25_charge_fault")); assert s.st(B+"charge_fault")=="off"

async def test_lock_keeps_its_reason_when_train_is_off(sim):
    s=sim; await s.setup(keep=True); await warm(s); s.v=23.9; await s.go(600); s.t=105; await s.go(20); assert s.st(B+"charge_fault")=="on"; s.on=False; await s.go(1500,10)
    print("LAST",s.st("input_text.train25_charge_last_stop"),"| STATUS",s.st("sensor.train25_charge_status")); assert "104" in s.st("input_text.train25_charge_last_stop")

async def test_forgotten_cable_then_drive_then_charge(sim):
    """locked because the cable was forgotten; driven; parked with the cable in: it charges again"""
    s=sim; s.v=23.9; s.cable=False; await s.setup(keep=True); await warm(s); await s.go(900); assert s.st(B+"charge_fault")=="on"
    await press(s,60); assert s.st(RUN)=="on", s.why(); assert s.st(B+"charge_fault")=="off"; assert "cable out" in s.st("input_text.train25_charge_last_stop")
    s.put(RUN,"off"); s.cable=True; await s.go(3600,20); assert s.st(PLUG)=="on", s.why(); assert s.st(B+"keep_ready")=="on"

async def test_other_lock_stays_after_a_drive(sim):
    s=sim; await s.setup(keep=True); await warm(s); s.v=23.9; await s.go(600); s.t=105; await s.go(20); s.t=80; s.cable=False; await s.go(60)
    await press(s,60); await press(s,60); assert s.st(RUN)=="on", s.why(); assert s.st(B+"charge_fault")=="on"; assert "104" in s.st("input_text.train25_charge_last_stop")

async def test_reason_after_a_start(sim):
    """Keep Ready on, plug on, cable out: the reason must be the start, not the switching off of Keep Ready"""
    s=sim; s.v=23.5; await s.setup(keep=True); await warm(s); await s.go(900); assert s.st(PLUG)=="on"; s.cable=False; await s.go(5); await press(s,60)
    assert s.st(RUN)=="on", s.why(); assert "cable out" in s.st("input_text.train25_charge_last_stop"), s.why(); assert "looks for the cable" in s.st("sensor.train25_charge_status")
