"""Deterministic ring layouts and matching 36-object Webots worlds."""
import json
from pathlib import Path
from surround_environment import make_layout

ROOT = Path(__file__).resolve().parent


def build():
    scenarios = {"description": "Complete one/two/three rings with passable radial corridors; sensor-only policy.",
                 "goal_mode": "radial_escape", "goal_radius_margin_m": 0.50,
                 "goal_x_m": 3.9, "episode_steps": 400}
    specifications = {"train": [(23, -0.03), (-25, 0.0), (27, 0.03)],
                      "evaluation": [(24, -0.015), (-26, 0.015)],
                      "heldout": [(-23.5, 0.02), (26.5, -0.02)]}
    scenarios["layout_parameters"] = {}
    for split, specs in specifications.items():
        params = [(layers, gap, offset) for layers in (1, 2, 3) for gap, offset in specs]
        scenarios[split] = [make_layout(*p) for p in params]
        scenarios["layout_parameters"][split] = [dict(layers=n, gap_degrees=g, radial_offset=o) for n, g, o in params]
    base = (ROOT / "worlds/rc_car_multi.wbt").read_text(encoding="utf-8")
    head = base[:base.index("DEF OBSTACLE_NODE Solid")]
    start, end = head.index("Viewpoint {"), head.index("Background {")
    head = head[:start] + '''Viewpoint {
  orientation -0.357406744337 0.357406744337 0.862856209461 1.717771517458
  fieldOfView 1.0
  position 0 -9 9
}
''' + head[end:]
    head = head.replace("translation 1.1 0 -0.025", "translation 0 0 -0.025").replace("size 4.5 4 0.05", "size 9.4 9.4 0.05")
    nodes = []
    colors = ("0.8 0.23 0.13", "0.92 0.60 0.1", "0.18 0.38 0.78")
    for index, (x, y) in enumerate(make_layout(3, 24, -0.015), 1):
        name = "OBSTACLE_NODE" + (f"_{index}" if index > 1 else "")
        color = colors[0 if index <= 8 else 1 if index <= 20 else 2]
        nodes.append(f'''DEF {name} Solid {{
  translation {x} {y} 0.125
  name "ring obstacle {index}"
  children [ Shape {{
    appearance PBRAppearance {{ baseColor {color} roughness 1 metalness 0 }}
    geometry DEF RING_BOX_{index} Box {{ size 0.14 0.45 0.25 }}
  }} ]
  boundingObject USE RING_BOX_{index}
}}
''')
    world = head + "".join(nodes)
    return {ROOT / "surround_scenarios.json": json.dumps(scenarios, indent=2) + "\n",
            ROOT / "worlds/rc_car_surround.wbt": world + "DEF CAR RcCar {}\n",
            ROOT / "worlds/rc_car_surround_replay.wbt": world + 'DEF CAR RcCar { controller "rc_car_surround_replay" }\n'}


if __name__ == "__main__":
    for path, content in build().items():
        path.write_text(content, encoding="utf-8")
    print("Generated surround scenarios and worlds.")
