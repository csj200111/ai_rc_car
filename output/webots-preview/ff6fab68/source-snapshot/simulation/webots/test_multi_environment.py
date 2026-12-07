"""Multi-layout collision coverage, sensor visibility and stop contracts."""
import json
import math
from pathlib import Path
from types import SimpleNamespace

from gym_environment import RcCarGymEnv
from learning_environment import RcCarEnvironment
from multi_environment import MultiObstacleEnvironment, intersects_box
from scenario_sets import scenario_path


def unit_checks():
    assert intersects_box((0, 0), 0, 0.275, 0.16, (0.1, 0))
    assert not intersects_box((0, 0), 0, 0.275, 0.16, (0.4, 0))
    assert intersects_box((0, 0), math.pi / 2, 0.275, 0.16, (0, 0.3))
    core = MultiObstacleEnvironment.__new__(MultiObstacleEnvironment)
    core.vehicle = {"measured": {"body_length_m": 0.275, "body_width_m": 0.16}}
    pos = [0.0, 0.0, 0.03]
    core.car = SimpleNamespace(getPosition=lambda: pos, getOrientation=lambda: [1,0,0,0,1,0,0,0,1])
    core.obstacle_positions = [[0.75, 0], [1.4, -0.5], [2.0, 0.5]]
    for obstacle in core.obstacle_positions:
        pos[:2] = obstacle
        assert core._collision(), "Collision must include every active obstacle"
    pos[:2] = [0, 0]
    assert not core._collision()
    pos[:2] = [2.6, 0]
    assert not core._outside_boundary() and RcCarEnvironment._outside_boundary(core)
    pos[0] = 2.8
    assert core._outside_boundary()
    scenarios = json.loads(scenario_path("multi").read_text(encoding="utf-8"))
    sets = [{json.dumps(sorted(p)) for p in scenarios[name]} for name in ("train", "evaluation", "heldout")]
    assert not sets[0] & sets[1] and not sets[0] & sets[2] and not sets[1] & sets[2]
    for split in ("train", "evaluation", "heldout"):
        for layout in scenarios[split]:
            assert len(layout) in (2, 3)
            assert max(p[0] for p in layout) + 0.07 + 0.275 / 2 < scenarios["goal_x_m"]
    core.dt, core.cfg = 16, {"action_interval_ms": 112}
    env = RcCarGymEnv(core, action_interval_ms=224, scenario_file=scenario_path("multi"))
    assert env.episode_steps == 120
    print("Multi unit checks passed: all-box collision, boundary, disjoint layouts, goal beyond boxes, 26.88s horizon.")


def integration_checks(core):
    results = {}
    core.reset(7, [[2.3, 1.4], [0.75, 0]])
    results["second_box_seen_by_us"] = 500 < core.channels[0][1] < 560
    results["unused_third_parked"] = core.obstacles[2].getField("translation").getSFVec3f()[:2] == [10, 10]
    core.reset(7, [[2.3, 1.4], [2.0, -1.4], [0.75, 0]])
    results["third_box_seen_by_us"] = 500 < core.channels[0][1] < 560
    results["three_in_diagnostics"] = len(core._info()["obstacles_xy"]) == 3
    core.reset(7, [[0.72, -0.1], [1.35, -0.55]])
    results["reset_stopped"] = all(m.getAvailableTorque() == 0 for m in core.motors.values())
    _, _, terminal, _, info = core.step(1, {"link": False})
    results["guard_still_stops"] = terminal and info["reason"] == "sensor" and all(m.getAvailableTorque() == 0 for m in core.motors.values())
    try:
        core.step(1)
        results["stop_latched"] = False
    except RuntimeError:
        results["stop_latched"] = True
    return {"passed": all(results.values()), "checks": results}


if __name__ == "__main__":
    unit_checks()
