"""Check passability, every collider, actual outer sensors and unchanged stop latch."""
import itertools
import json
import math
from pathlib import Path
from types import SimpleNamespace

from gym_environment import RcCarGymEnv
from multi_environment import intersects_box
from surround_environment import SurroundEnvironment

ROOT = Path(__file__).resolve().parent


def unit_checks():
    data = json.loads((ROOT / "surround_scenarios.json").read_text())
    diagonal_radius = math.hypot(0.275, 0.16) / 2
    sets = [{json.dumps(sorted(p)) for p in data[s]} for s in ("train", "evaluation", "heldout")]
    assert all(not a & b for a, b in itertools.combinations(sets, 2))
    minimum_gap, minimum_margin = float("inf"), float("inf")
    for split in ("train", "evaluation", "heldout"):
        for layout, params in zip(data[split], data["layout_parameters"][split]):
            assert len(layout) == (8, 20, 36)[params["layers"] - 1]
            # Closest surface distance of every pair of actual axis-aligned boxes.
            gap = min(math.hypot(max(0, abs(x-X)-0.14), max(0, abs(y-Y)-0.45))
                      for (x,y), (X,Y) in itertools.combinations(layout, 2))
            assert gap > 0.46
            minimum_gap = min(minimum_gap, gap)
            angle = math.radians(params["gap_degrees"])
            ux, uy = math.cos(angle), math.sin(angle)
            # Conservative swept circumscribed car circle along a radial exit.
            margin = min(abs(-uy*x+ux*y) - (0.07*abs(uy)+0.225*abs(ux)) - diagonal_radius
                         for x,y in layout if x*ux+y*uy > 0)
            assert margin > 0.07
            minimum_margin = min(minimum_margin, margin)
            goal = max(math.hypot(*p) for p in layout) + data["goal_radius_margin_m"]
            assert data["goal_radius_margin_m"] > math.hypot(.07,.225) + diagonal_radius
            for index in range(401):
                d = goal * index / 400
                assert not any(intersects_box((ux*d,uy*d), angle, .275,.16,p) for p in layout)
            # Every obstacle ring surrounds the origin (angular spacing <= 45 deg).
            offset = 0
            for count in (8,12,16)[:params["layers"]]:
                points = layout[offset:offset+count]; offset += count
                angles = sorted(math.atan2(y,x) % (2*math.pi) for x,y in points)
                assert max((angles[(i+1)%count]-angles[i]) % (2*math.pi) for i in range(count)) < math.pi/4+1e-6
    core = SurroundEnvironment.__new__(SurroundEnvironment)
    pos=[0.,0.,.03]
    core.car=SimpleNamespace(getPosition=lambda:pos, getOrientation=lambda:[1,0,0,0,1,0,0,0,1])
    core.vehicle={"measured":{"body_length_m":.275,"body_width_m":.16}}
    core.obstacle_positions=data["train"][-1]
    for p in core.obstacle_positions:
        pos[:2]=p
        assert core._collision()
    import random
    rng=random.Random(7)
    for _ in range(5000):
        pos[:2]=[rng.uniform(-4,4),rng.uniform(-4,4)]
        yaw=rng.uniform(-math.pi,math.pi)
        core.car.getOrientation=lambda:[math.cos(yaw),-math.sin(yaw),0,math.sin(yaw),math.cos(yaw),0,0,0,1]
        expected=any(intersects_box(pos,yaw,.275,.16,p) for p in core.obstacle_positions)
        assert core._collision()==expected
    core.dt,core.cfg=16,{"action_interval_ms":112}
    env=RcCarGymEnv(core,action_interval_ms=224,scenario_file=ROOT/"surround_scenarios.json")
    assert env.episode_steps==200
    pos[:2]=[-2,2]
    assert env._progress()==math.sqrt(8) and not core._outside_boundary()
    assert env._goal()>3.8
    pos[0]=4.46
    assert core._outside_boundary()
    from test_gym_task import CoreFixture
    for reason in (None, "sensor"):
        fixture = CoreFixture(reason)
        fixture.car = SimpleNamespace(getPosition=lambda: [-fixture.x, 0, 0])
        fixture.obstacle_positions = [[0.7, 0]]
        radial = RcCarGymEnv(fixture, scenario_file=ROOT/"surround_scenarios.json")
        obs, _, terminal, _, info = radial.step(1)
        assert terminal and fixture.driven == 0
        assert info["is_success"] == (reason is None)
        if reason is None:
            assert obs[-4:].tolist() == [1,0,0,0]
        else:
            assert info["reason"] == "sensor" and info["applied_action"] == 0
        try:
            radial.step(1)
            raise AssertionError("Radial goal must latch stop")
        except RuntimeError:
            pass
    print(json.dumps({"passed":True,"minimum_surface_gap_m":minimum_gap,"minimum_swept_body_margin_m":minimum_margin,"layouts":21}))


def integration_checks(core):
    data=json.loads((ROOT/"surround_scenarios.json").read_text())
    checks={}
    for case_id in (0,3,6):
        _,info=core.reset(7,data["train"][case_id])
        checks[f"layers_{info['layers']}_reset_stopped"]=all(m.getAvailableTorque()==0 for m in core.motors.values())
        checks[f"layers_{info['layers']}_positions"]=all(node.getField("translation").getSFVec3f()[:2]==xy for node,xy in zip(core.obstacles,core.obstacle_positions))
    # A box in the final ring slot must really reach the sensor, not just collision code.
    layout=[[20+i,20] for i in range(36)]
    layout[-1]=[.75,0]
    core.reset(7,layout)
    checks["last_box_seen_by_us"]=500<core.channels[0][1]<560
    core.reset(7,data["train"][0])
    checks["unused_boxes_parked"]=all(node.getField("translation").getSFVec3f()[0]>20 for node in core.obstacles[8:])
    _,_,terminal,_,info=core.step(1,{"link":False})
    checks["link_loss_stops"]=terminal and info["reason"]=="sensor" and all(m.getAvailableTorque()==0 for m in core.motors.values())
    try:
        core.step(1)
        checks["stop_latched"]=False
    except RuntimeError:
        checks["stop_latched"]=True
    from guard_profiles import configure

    def warm(values, profile):
        configure(core,profile)
        core.reset(7,data["train"][0])
        faults={"raw_values":values}
        for _ in range(6*core.cfg["sample_interval_ms"]//core.dt):
            core._drive(0);core._tick();core._measure(faults)
        return faults

    faults=warm([350,600,600],"strict")
    _,_,terminal,_,info=core.step(1,faults)
    checks["strict_350mm_still_latches"]=terminal and info["reason"]=="blocked"
    faults=warm([350,600,600],"clearance_v1")
    _,_,terminal,_,info=core.step(1,faults)
    checks["clearance_350mm_not_blocked"]=not terminal and not info["action_blocked"]
    faults=warm([700,800,600],"clearance_v1")
    _,_,terminal,_,info=core.step(1,faults)
    checks["unsafe_forward_stopped_without_ending"]=not terminal and info["action_blocked"] and all(m.getAvailableTorque()==0 for m in core.motors.values())
    # The next explicit AI turn is accepted; no turn is inserted automatically.
    for _ in range(2):
        _,_,terminal,_,info=core.step(3,faults)
    checks["explicit_turn_can_recover"]=not terminal and info["applied_action"]==3
    faults=warm([150,600,600],"clearance_v1")
    _,_,terminal,_,info=core.step(1,faults)
    checks["close_front_still_latched"]=terminal and info["reason"]=="blocked"
    faults=warm([700,800,600],"clearance_v1")
    core.turn_at=core._now()-core.bridge.turn_limit_ms
    _,_,terminal,_,info=core.step(1,faults)
    checks["soft_block_cannot_reset_turn_timer"]=terminal and info["reason"]=="turn_limit"
    warm([700,600,600],"clearance_v1")
    _,_,terminal,_,info=core.step(1,{"link":False})
    checks["clearance_link_loss_still_latched"]=terminal and info["reason"]=="sensor"
    configure(core,"strict")
    return {"passed":all(checks.values()),"checks":checks}


if __name__ == "__main__":
    unit_checks()
