"""One to three complete obstacle rings; sensors and MCU guards are unchanged."""
import math

from learning_environment import RcCarEnvironment
from multi_environment import MultiObstacleEnvironment

CAPACITY = 36
RADII = (1.25, 2.30, 3.35)
COUNTS = (8, 12, 16)


def make_layout(layers, gap_degrees, radial_offset=0):
    """Each ring has a gap centred on the same ray, with other gaps all around."""
    positions = []
    for radius, count in zip(RADII[:layers], COUNTS[:layers]):
        for index in range(count):
            angle = math.radians(gap_degrees + (index + 0.5) * 360 / count)
            positions.append([round((radius + radial_offset) * math.cos(angle), 7),
                              round((radius + radial_offset) * math.sin(angle), 7)])
    return positions


class SurroundEnvironment(MultiObstacleEnvironment):
    def __init__(self, robot):
        RcCarEnvironment.__init__(self, robot)
        self.obstacles = [self.obstacle] + [robot.getFromDef(f"OBSTACLE_NODE_{i}") for i in range(2, CAPACITY + 1)]
        if any(node is None for node in self.obstacles):
            raise RuntimeError("Surround world requires all 36 obstacle nodes")
        self.obstacle_positions = []

    def reset(self, seed=0, obstacle_xy=None):
        layout = obstacle_xy if obstacle_xy is not None else make_layout(3, 25)
        if len(layout) not in (8, 20, 36) or any(len(p) != 2 or not all(math.isfinite(v) for v in p) for p in layout):
            raise ValueError("Surround layouts require 8, 20 or 36 finite positions")
        self._drive(0)
        self.obstacle_positions = [list(p) for p in layout]
        for index, node in enumerate(self.obstacles):
            # Park inactive boxes separately, beyond sensors and the entire floor.
            xy = layout[index] if index < len(layout) else [20 + index, 20]
            node.getField("translation").setSFVec3f([*xy, 0.125])
        return RcCarEnvironment.reset(self, seed, layout[0])

    def _info(self):
        info = super()._info()
        info["layers"] = {8: 1, 20: 2, 36: 3}[len(self.obstacle_positions)]
        return info

    def _outside_boundary(self):
        return max(abs(v) for v in self.car.getPosition()[:2]) > 4.45
