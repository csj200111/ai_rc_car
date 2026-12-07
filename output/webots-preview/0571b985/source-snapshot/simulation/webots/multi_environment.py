"""Two/three-obstacle task sharing the unchanged sensor and firmware guards."""
import math
from learning_environment import RcCarEnvironment


def intersects_box(position, yaw, length, width, obstacle):
    """Separating-axis test for car footprint versus the fixed world box."""
    ux, uy = (math.cos(yaw), math.sin(yaw)), (-math.sin(yaw), math.cos(yaw))
    delta = (position[0] - obstacle[0], position[1] - obstacle[1])
    for ax in (ux, uy, (1, 0), (0, 1)):
        distance = abs(delta[0] * ax[0] + delta[1] * ax[1])
        body = length / 2 * abs(ux[0] * ax[0] + ux[1] * ax[1]) + width / 2 * abs(uy[0] * ax[0] + uy[1] * ax[1])
        box = 0.07 * abs(ax[0]) + 0.225 * abs(ax[1])
        if distance > body + box:
            return False
    return True


class MultiObstacleEnvironment(RcCarEnvironment):
    def __init__(self, robot):
        super().__init__(robot)
        self.obstacles = [self.obstacle] + [robot.getFromDef(f"OBSTACLE_NODE_{i}") for i in (2, 3)]
        if any(node is None for node in self.obstacles):
            raise RuntimeError("Multi task requires the rc_car_multi world with three obstacle nodes")
        self.obstacle_positions = []

    def reset(self, seed=0, obstacle_xy=None):
        layout = obstacle_xy if obstacle_xy is not None else [[0.72, -0.10], [1.35, -0.55]]
        if len(layout) not in (2, 3) or any(len(p) != 2 or not all(math.isfinite(v) for v in p) for p in layout):
            raise ValueError("Multi layout needs two or three finite x/y positions")
        self._drive(0)
        self.obstacle_positions = [list(p) for p in layout]
        for i, node in enumerate(self.obstacles):
            # Unused third obstacle is outside the floor and sensor range.
            xy = self.obstacle_positions[i] if i < len(layout) else [10.0, 10.0]
            node.getField("translation").setSFVec3f([*xy, 0.125])
        return super().reset(seed, self.obstacle_positions[0])

    def _info(self):
        info = super()._info()
        info["obstacles_xy"] = [list(p) for p in self.obstacle_positions]
        return info

    def _collision(self):
        matrix = self.car.getOrientation()
        yaw = math.atan2(matrix[3], matrix[0])
        measured = self.vehicle["measured"]
        return any(intersects_box(self.car.getPosition(), yaw, measured["body_length_m"],
                   measured["body_width_m"], p) for p in self.obstacle_positions)

    def _outside_boundary(self):
        x, y = self.car.getPosition()[:2]
        return x < -0.4 or x > 2.7 or abs(y) > 1.75
