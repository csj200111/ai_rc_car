"""Task-level contracts at goal/safety/time-limit boundaries, without Webots."""
from types import SimpleNamespace
import numpy as np
from gym_environment import RcCarGymEnv


class CoreFixture:
    def __init__(self, reason=None, truncated=False):
        self.x = 1.19
        self.car = SimpleNamespace(getPosition=lambda: [self.x, 0, 0])
        self.reason, self.done, self.applied = reason, False, 1
        self.truncated = truncated
        self.driven = 1

    def _drive(self, action):
        self.driven = action

    def _info(self):
        return {"reason": self.reason, "stop_diagnostic": None,
                "applied_action": self.applied, "channels": [], "ir_response_coverage": []}

    def step(self, action, baseline=False):
        if self.done:
            raise RuntimeError("Reset required")
        if type(action) is not int or action not in range(4):
            self._drive(0)
            self.done = True
            raise ValueError("Invalid action")
        self.x = 1.21
        self.done = self.reason is not None or self.truncated
        if self.done:
            self._drive(0)
            self.applied = 0
        return [0.0] * 15 + [0.0, 1.0, 0.0, 0.0], 999, self.reason is not None, self.truncated, self._info()


def run():
    # Longer decisions must preserve wall-clock horizon, without changing the
    # sensor period or firmware transition/turn limits.
    for interval, expected_steps in ((112, 160), (224, 80)):
        core = CoreFixture()
        core.dt, core.cfg = 16, {"action_interval_ms": 112, "sample_interval_ms": 112}
        env = RcCarGymEnv(core, action_interval_ms=interval)
        assert env.episode_steps == expected_steps
        assert interval * env.episode_steps == 17920
        assert core.cfg == {"action_interval_ms": interval, "sample_interval_ms": 112}
    for invalid_interval in (0, 150, 224.0, True):
        try:
            RcCarGymEnv(CoreFixture(), action_interval_ms=invalid_interval)
            raise AssertionError("Invalid interval accepted")
        except ValueError:
            pass
    for reason, truncated in [(None, False), ("sensor", False), (None, True)]:
        core = CoreFixture(reason, truncated)
        env = RcCarGymEnv(core)
        obs, reward, terminal, time_limit, info = env.step(np.int64(1))
        if reason is None and not truncated:
            assert terminal and not time_limit and info["is_success"]
            assert reward == 5.19 and obs[-4:].tolist() == [1, 0, 0, 0]
        else:
            assert not info["is_success"] and info["reason"] == reason
            assert time_limit == truncated and reward < 5
        assert core.driven == 0 and core.done
        try:
            env.step(1)
            raise AssertionError("Automatic restart")
        except RuntimeError:
            pass
    for invalid in (1.0, True, np.float64(1.0), np.bool_(True), -1, 4):
        core = CoreFixture()
        try:
            RcCarGymEnv(core).step(invalid)
            raise AssertionError("Invalid action accepted")
        except ValueError:
            assert core.driven == 0
    print("Gym task checks passed: goal stop/observation, safety priority, truncation, invalid actions, no implicit restart.")


if __name__ == "__main__":
    run()
