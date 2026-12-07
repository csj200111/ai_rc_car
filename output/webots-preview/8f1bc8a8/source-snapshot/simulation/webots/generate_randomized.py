"""Seeded, disjoint crossed-course families fixed before policy evaluation."""
import json
import math
import random
from pathlib import Path
from staggered_geometry import layout, ray_gaps, path_to_exit, clearance

ROOT = Path(__file__).resolve().parent


def build_data():
    data = dict(revision=1, goal_mode="x_progress", goal_x_m=4.8,
                episode_steps=600, description="Random geometry, initial yaw and sensor error; simulation assumptions")
    for split, seed, count in (("train", 71201, 16), ("evaluation", 81201, 6), ("heldout", 91201, 24)):
        rng = random.Random(seed)
        cases = []
        attempts = 0
        while len(cases) < count:
            attempts += 1
            if attempts > 3000:
                raise RuntimeError("Insufficient reachable randomized courses")
            mirror = 1 if len(cases) % 2 == 0 else -1
            phase, rotation, offset = rng.uniform(14, 21), rng.uniform(-5, 5), rng.uniform(-.04, .08)
            boxes = layout(phase, rotation, mirror, offset)
            # Width expansion preserves origin-ray coverage; small radial/tangent
            # changes are checked again. No evaluation trajectory labels are used.
            for b in boxes:
                b[0] += rng.uniform(-.015, .015)
                b[1] += rng.uniform(-.015, .015)
                b[3] *= rng.uniform(1.0, 1.05)
            if ray_gaps(boxes):
                continue
            try:
                path = path_to_exit(boxes, padding=.29)
            except ValueError:
                continue
            margin = min(clearance(boxes, a[0]+(b[0]-a[0])*t/4, a[1]+(b[1]-a[1])*t/4)
                         for a, b in zip(path, path[1:]) for t in range(5))
            if margin < .27:
                continue
            case = dict(kind="staggered", boxes=boxes, goal_x_m=4.8,
                        initial_yaw=rng.uniform(-.25, .25), mirror=mirror,
                        us_noise_std_mm=rng.uniform(2, 10),
                        sensor_bias=[rng.uniform(-10, 10), rng.uniform(-18, 18), rng.uniform(-18, 18)],
                        ir_extra_std_adc=rng.uniform(0, 5), minimum_path_clearance_m=margin)
            cases.append(case)
        # Empty controls retain the requirement to start straight even at a
        # changed global heading: global yaw is not an observation feature.
        for i in range(4 if split != "evaluation" else 2):
            cases.append(dict(kind="clear", boxes=[], goal_x_m=rng.uniform(1.0, 1.8),
                              initial_yaw=rng.uniform(-.25, .25), us_noise_std_mm=5,
                              sensor_bias=[rng.uniform(-5, 5) for _ in range(3)], ir_extra_std_adc=3))
        data[split] = cases
        data[split+"_seed"] = seed
    return data


if __name__ == "__main__":
    data = build_data()
    (ROOT / "randomized_scenarios.json").write_text(json.dumps(data, indent=2)+"\n", encoding="utf-8")
    world = (ROOT / "worlds/rc_car_staggered.wbt").read_text(encoding="utf-8")
    (ROOT / "worlds/rc_car_randomized.wbt").write_text(world, encoding="utf-8")
    print({s: len(data[s]) for s in ("train", "evaluation", "heldout")}, flush=True)
