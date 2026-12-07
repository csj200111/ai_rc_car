"""Webots reset/step prototype. No Gym dependency or trained policy yet.

Firmware sensor/guard logic is real; sensor/dynamics fits cover only limited measurements.
World truth is restricted to reward/termination/info, never the policy observation.
"""
import json
import math
from pathlib import Path
import random

from firmware_bridge import FirmwareBridge, observation
from drive_model import wheel_targets
from ir_response import IrResponse

ROOT = Path(__file__).resolve().parent


class RcCarEnvironment:
    def __init__(self, robot):
        self.robot = robot
        self.vehicle = json.loads((ROOT / "vehicle.json").read_text(encoding="utf-8"))
        self.cfg = json.loads((ROOT / "environment_config.json").read_text(encoding="utf-8"))
        self.dt = int(robot.getBasicTimeStep())
        for interval in (self.cfg["sample_interval_ms"], self.cfg["action_interval_ms"]):
            if interval % self.dt:
                raise ValueError("Intervals must be multiples of basicTimeStep")
        self.ir_response = IrResponse()
        self.ir_coverage = ["not_sampled", "not_sampled"]
        self.sensor_distances = [None, None, None]
        self.bridge = FirmwareBridge()
        self.car = robot.getSelf()
        self.obstacle = robot.getFromDef("OBSTACLE_NODE")
        if self.obstacle is None:
            raise RuntimeError("Learning world requires DEF OBSTACLE_NODE")
        self.motors = {name: robot.getDevice(name) for name in ("FL", "FR", "RL", "RR")}
        self.sensors = [robot.getDevice(s["name"]) for s in self.vehicle["sensor_mounts"]]
        for sensor in self.sensors:
            sensor.enable(self.dt)
        self._drive(0)
        for _ in range(math.ceil(500 / self.dt)):
            self._tick()
        self.car.saveState("environment_initial")
        self.done = True

    def _now(self):
        return round(self.robot.getTime() * 1000)

    def _tick(self):
        if self.robot.step(self.dt) == -1:
            raise RuntimeError("Webots closed")

    def _drive(self, action):
        p = self.vehicle["preview_only"]
        targets = wheel_targets(self.vehicle, action)
        for name, motor in self.motors.items():
            active = targets[name] > 0
            motor.setPosition(float("inf"))
            motor.setAvailableTorque(p["motor_max_torque_nm"] if active else 0)
            motor.setVelocity(targets[name])

    def _measure(self, faults):
        now = self._now()
        link = faults.get("link", True)
        if now >= self.next_sample:
            self.next_sample = now + self.cfg["sample_interval_ms"]
            for ch, sensor in enumerate(self.sensors):
                if ch in faults.get("drop_channels", ()) or not link:
                    continue
                distance = sensor.getValue()
                self.sensor_distances[ch] = distance if math.isfinite(distance) else None
                status = int(math.isfinite(distance) and distance > 0)
                if ch == 0:
                    value = distance * 1000 + self.rng.gauss(0, self.cfg["us_noise_std_mm"]) if status else 0
                else:
                    value, status, coverage = self.ir_response.sample(
                        "IL" if ch == 1 else "IR", distance, self.rng,
                        noise=self.cfg["ir_empirical_noise"], outside=self.cfg["ir_outside_measured_range"])
                    self.ir_coverage[ch - 1] = coverage
                if status and hasattr(self, "sensor_bias"):
                    value += self.sensor_bias[ch]
                    if ch and self.ir_extra_std_adc > 0:
                        value += self.rng.gauss(0, self.ir_extra_std_adc)
                if ch in faults.get("invalid_channels", ()):
                    status = 0
                if "raw_values" in faults:
                    value = faults["raw_values"][ch]
                self.bridge.publish(ch, status, max(0, min(4095, round(value))), now)
        self.channels = self.bridge.read(now, link)

    def reset(self, seed=0, obstacle_xy=None):
        self._drive(0)
        self.car.loadState("environment_initial")
        self.car.resetPhysics()
        if getattr(self, "initial_yaw", 0.0):
            self.car.getField("rotation").setSFRotation([0, 0, 1, self.initial_yaw])
            self.car.resetPhysics()
        self.bridge.reset()
        self.stop_diagnostic = None
        self.action_blocked, self.blocked_requests = False, 0
        self.sensor_distances = [None, None, None]
        self.ir_coverage = ["not_sampled", "not_sampled"]
        self.rng = random.Random(seed)
        self.obstacle_xy = list(obstacle_xy) if obstacle_xy is not None else [self.rng.uniform(0.7, 1.05), self.rng.uniform(-0.12, 0.12)]
        self.obstacle.getField("translation").setSFVec3f([*self.obstacle_xy, 0.125])
        self.steps, self.applied, self.target = 0, 0, 0
        self.changed_at, self.turn_at, self.next_sample = self._now(), None, self._now()
        self.done, self.reason = False, None
        # Stop throughout median warm-up + three distinct FAR confirmations.
        for _ in range(math.ceil(6 * self.cfg["sample_interval_ms"] / self.dt)):
            self._drive(0)
            self._tick()
            self._measure({})
        return observation(self.channels, self.applied), self._info()

    def _recoverable_block(self, guard, action):
        # Reject the requested motion, never substitute a planner-selected turn.
        # Sensor/close-front/both-side faults remain latched. The next policy
        # decision may explicitly request an allowed direction.
        return (self.cfg.get("guard_profile", "strict") == "clearance_v1" and guard == 2
                and action in (1, 2, 3) and self.bridge.guard(0) == 0
                and any(self.bridge.guard(turn) == 0 for turn in (2, 3)))

    def baseline_action(self):
        return self.bridge.select(self.target)

    def step_baseline(self):
        # B7 selects again on each new sensor snapshot, unlike an external
        # policy which holds a requested action for an action interval.
        return self.step(0, baseline=True)

    def _info(self):
        return {"channels": self.channels, "applied_action": self.applied, "reason": self.reason,
                "preview_only": not self.cfg["calibrated_for_training"], "obstacle_xy": self.obstacle_xy,
                "ir_response_coverage": list(self.ir_coverage),
                "stop_diagnostic": self.stop_diagnostic,
                "action_blocked": getattr(self, "action_blocked", False),
                "blocked_requests": getattr(self, "blocked_requests", 0)}

    def _capture_stop(self, action):
        if self.stop_diagnostic is None:
            self.stop_diagnostic = {
                "time_ms": self._now(), "requested_action": action,
                "previous_applied": self.applied, "reason": self.reason,
                "channels": [list(row) for row in self.channels],
                "sensor_distance_m": list(self.sensor_distances),
                "ir_coverage": list(self.ir_coverage),
                "position_m": list(self.car.getPosition()),
            }

    def _collision(self):
        # Separating-axis footprint check against the single rectangular box.
        # World truth for termination only. Sensor readings do not enter this check.
        pos, matrix = self.car.getPosition(), self.car.getOrientation()
        yaw = math.atan2(matrix[3], matrix[0])
        ux, uy = (math.cos(yaw), math.sin(yaw)), (-math.sin(yaw), math.cos(yaw))
        delta = (pos[0] - self.obstacle_xy[0], pos[1] - self.obstacle_xy[1])
        m = self.vehicle["measured"]
        for ax in (ux, uy, (1, 0), (0, 1)):
            distance = abs(delta[0] * ax[0] + delta[1] * ax[1])
            body = m["body_length_m"] / 2 * abs(ux[0] * ax[0] + ux[1] * ax[1]) + m["body_width_m"] / 2 * abs(uy[0] * ax[0] + uy[1] * ax[1])
            box = 0.07 * abs(ax[0]) + 0.225 * abs(ax[1])
            if distance > body + box:
                return False
        return True

    def _outside_boundary(self):
        return max(abs(v) for v in self.car.getPosition()[:2]) > 1.3

    def step(self, action, faults=None, *, baseline=False):
        if self.done:
            raise RuntimeError("Episode ended; explicit reset is required")
        if type(action) is not int or action not in range(4):
            self._drive(0)
            self.applied, self.done, self.reason = 0, True, "invalid_action"
            raise ValueError("Action must be integer 0=stop, 1=forward, 2=left, 3=right")
        faults = faults or {}
        self.action_blocked = False
        start = self.car.getPosition()
        start_yaw = math.atan2(self.car.getOrientation()[3], self.car.getOrientation()[0])
        for _ in range(self.cfg["action_interval_ms"] // self.dt):
            self._measure(faults)
            if baseline:
                action = self.baseline_action()
            now = self._now()
            guard = self.bridge.guard(action)
            if self._recoverable_block(guard, action):
                if not self.action_blocked:
                    self.blocked_requests += 1
                self.action_blocked = True
                action = 0
            elif guard:
                self.reason = "sensor" if guard == 1 else ("near_obstacle" if self.cfg.get("guard_profile") == "proximity_v2" else "blocked")
            if action in (2, 3) and self.turn_at is None:
                self.turn_at = now
            if self.cfg.get("guard_profile") != "proximity_v2" and self.turn_at is not None and now - self.turn_at >= self.bridge.turn_limit_ms:
                self.reason = self.reason or "turn_limit"
            if self.reason:
                self._capture_stop(action)
                self.done, self.applied = True, 0
                self._drive(0)
                break
            if action != self.target:
                self.target, self.changed_at = action, now
            self.applied = action if now - self.changed_at >= self.bridge.settle_ms else 0
            if self.applied == 1:
                self.turn_at = None
            self._drive(self.applied)
            self._tick()
            if self._collision():
                self.reason, self.done = "collision", True
            elif self._outside_boundary():
                self.reason, self.done = "boundary", True
            if self.done:
                self._capture_stop(action)
                self.applied = 0
                self._drive(0)
                break
        self._measure(faults)
        if baseline:
            action = self.baseline_action()
        guard = self.bridge.guard(action)
        if not self.done and guard:
            if self._recoverable_block(guard, action):
                if not self.action_blocked:
                    self.blocked_requests += 1
                self.action_blocked = True
                self.target, self.changed_at = 0, self._now()
                self.applied = 0
                self._drive(0)
            else:
                self.reason = "sensor" if guard == 1 else ("near_obstacle" if self.cfg.get("guard_profile") == "proximity_v2" else "blocked")
                self._capture_stop(action)
                self.done, self.applied = True, 0
                self._drive(0)
        self.steps += 1
        truncated = not self.done and self.steps >= self.cfg["episode_steps"]
        terminated = self.done
        if truncated:
            self.reason, self.done, self.applied = "time_limit", True, 0
            self._drive(0)
        end = self.car.getPosition()
        progress = (end[0] - start[0]) * math.cos(start_yaw) + (end[1] - start[1]) * math.sin(start_yaw)
        reward = progress * 10 - 0.005 - (1.0 if terminated else 0.0)
        return observation(self.channels, self.applied), reward, terminated, truncated, self._info()

    def close(self):
        self._drive(0)
        self.bridge.close()
