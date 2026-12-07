"""Gymnasium adapter for a live Webots core; no hardware or serial access."""
import json
import math
from pathlib import Path

import gymnasium as gym
import numpy as np
from task_reward import PROFILES, task_reward
from guard_profiles import configure

ROOT = Path(__file__).resolve().parent


class RcCarGymEnv(gym.Env):
    metadata = {"render_modes": []}

    def __init__(self, core, split="train", *, action_interval_ms=None, reward_profile="world_x_progress_v1", shaping_gamma=0.99, scenario_file=None, guard_profile="strict"):
        super().__init__()
        if reward_profile not in PROFILES or not 0 < shaping_gamma <= 1:
            raise ValueError("Invalid reward profile or discount")
        self.reward_profile, self.shaping_gamma = reward_profile, shaping_gamma
        self.action_interval_ms = action_interval_ms or getattr(core, "cfg", {}).get("action_interval_ms", 112)
        self.core = core
        configure(core, guard_profile)
        self.guard_profile = guard_profile
        self.scenarios = json.loads(Path(scenario_file or ROOT / "training_scenarios.json").read_text(encoding="utf-8"))
        if split not in ("train", "evaluation"):
            raise ValueError("Unknown scenario split")
        assert not {json.dumps(p) for p in self.scenarios["train"]} & {json.dumps(p) for p in self.scenarios["evaluation"]}
        self.split = split
        self.episode_steps = self.scenarios["episode_steps"]
        if action_interval_ms is not None:
            if type(action_interval_ms) is not int or action_interval_ms not in (112, 224):
                raise ValueError("Action interval must be 112 or 224 ms")
            nominal = json.loads((ROOT / "environment_config.json").read_text(encoding="utf-8"))["action_interval_ms"]
            duration = self.episode_steps * nominal
            if action_interval_ms % core.dt or duration % action_interval_ms:
                raise ValueError("Action interval must divide task duration and match physics ticks")
            self.episode_steps = duration // action_interval_ms
            core.cfg["action_interval_ms"] = action_interval_ms
        self.observation_space = gym.spaces.Box(0, 1, (19,), dtype=np.float32)
        self.action_space = gym.spaces.Discrete(4)
        self.render_mode = None
        self.case_id = None

    def reset(self, *, seed=None, options=None):
        super().reset(seed=seed)
        cases = self.scenarios[self.split]
        requested = (options or {}).get("case_id")
        if requested is not None and (type(requested) is not int or requested not in range(len(cases))):
            raise ValueError("case_id outside selected split")
        self.case_id = int(self.np_random.integers(len(cases))) if requested is None else requested
        noise_seed = int(self.np_random.integers(2**31))
        self.core.cfg["episode_steps"] = self.episode_steps
        obs, info = self.core.reset(noise_seed, cases[self.case_id])
        self.start_time_ms = self.core._now()
        return np.asarray(obs, dtype=np.float32), self._info(info)

    def _info(self, info):
        # New nested objects each step. Convert absolute simulator time to episode
        # time so seeded Gym checks do not mistake wall-clock offsets for randomness.
        info = json.loads(json.dumps(info))
        if info["stop_diagnostic"] is not None:
            info["stop_diagnostic"]["time_ms"] -= self.start_time_ms
        info.update(case_id=self.case_id, split=self.split,
                    is_success=info["reason"] == "goal")
        return info

    def step(self, action):
        # Only normalize integer scalars from Discrete, never round floats to actions.
        if isinstance(action, (int, np.integer)) and not isinstance(action, (bool, np.bool_)):
            action = int(action)
        return self._step(action)

    def step_baseline(self):
        return self._step(0, baseline=True)

    def _progress(self):
        position = self.core.car.getPosition()
        return math.hypot(*position[:2]) if self.scenarios.get("goal_mode") == "radial_escape" else position[0]

    def _goal(self):
        if hasattr(self.core, "goal_distance_m"):
            return self.core.goal_distance_m
        if self.scenarios.get("goal_mode") == "radial_escape":
            return max(math.hypot(*p) for p in self.core.obstacle_positions) + self.scenarios["goal_radius_margin_m"]
        return self.scenarios["goal_x_m"]

    def _step(self, action, baseline=False):
        clear = (self.reward_profile in ("navigation_v3", "clearance_v4") and self.core.channels[0][1] > 900 and
                 all(row[2] and row[1] < 600 for row in self.core.channels[1:]))
        start_x = self._progress()
        obs, _, terminated, truncated, info = self.core.step(action, baseline=baseline)
        x = self._progress()
        # Safety/physical termination takes priority over reaching the goal.
        if not terminated and not truncated and x >= self._goal():
            self.core._drive(0)
            self.core.done, self.core.applied, self.core.reason = True, 0, "goal"
            terminated = True
            # Applied action must match stopped torque in the returned observation.
            obs[-4:] = [1.0, 0.0, 0.0, 0.0]
            info = self.core._info()
        reward = task_reward(self.reward_profile, start_x, x, terminated,
                             info["reason"], self.action_interval_ms, self.shaping_gamma)
        if self.guard_profile == "clearance_v1" and info.get("action_blocked", False):
            reward -= 0.1  # Do not reward repeatedly requesting an unsafe direction.
        if self.reward_profile == "clearance_v4":
            # Ground truth is a training cost only, never a policy input.
            distances = [d for d in self.core.sensor_distances if d is not None and math.isfinite(d)]
            if distances:
                reward -= 0.15 * max(0.0, (.30-min(distances))/.30)
        if clear and action in (2, 3):
            reward -= 0.08
        # Suppress ODE round-off (~2e-17 reward at rest); this is far below
        # sensor/motion resolution, not a relaxation of any safety threshold.
        return np.asarray(obs, dtype=np.float32), round(float(reward), 9), terminated, truncated, self._info(info)

    def close(self):
        self.core.close()
