"""Interactive frozen PPO playback with the exact evaluation seeds/contract."""
import hashlib
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO
from gym_environment import RcCarGymEnv
from learning_environment import RcCarEnvironment
from policy_evaluation import LAYOUTS
from multi_environment import MultiObstacleEnvironment
from surround_environment import SurroundEnvironment
from staggered_environment import StaggeredEnvironment
from scenario_sets import scenario_path

ROOT = Path(__file__).resolve().parent
MODEL = ROOT.parents[1] / "output/webots-preview/bf1a5e3f/ppo-continued.zip"
MODEL_SHA256 = "3cd1f914e39c1de86ffb4cddac8232fb4995907af3aefc938c9129b7d38752cd"


class ManualStop(Exception):
    pass


class ReplayCore(RcCarEnvironment):
    def __init__(self, robot, keyboard=None):
        self.keyboard, self.pending, self.held = keyboard, set(), set()
        self.interruptible = False
        super().__init__(robot)

    def _tick(self):
        super()._tick()
        if self.keyboard is not None:
            pressed = set()
            key = self.keyboard.getKey()
            while key != -1:
                pressed.add(key & 0xffff)
                key = self.keyboard.getKey()
            self.pending.update(pressed - self.held)
            self.held = pressed
        # Capture keys every physics tick, even inside a 224 ms policy step.
        if self.interruptible and self.pending & {ord("S"), ord("0")}:
            self._drive(0)
            raise ManualStop()


class ReplayMultiCore(ReplayCore, MultiObstacleEnvironment):
    pass


class ReplaySurroundCore(ReplayCore, SurroundEnvironment):
    pass


class ReplayStaggeredCore(ReplayCore, StaggeredEnvironment):
    pass


class Replay:
    def __init__(self, robot, keyboard=None, *, model_path=MODEL, model_sha256=MODEL_SHA256, scenario_set="single", failed_index=3):
        self.model_path, self.model_sha256 = Path(model_path), model_sha256
        self.scenario_set, self.failed_index = scenario_set, failed_index
        if hashlib.sha256(self.model_path.read_bytes()).hexdigest() != model_sha256:
            raise RuntimeError("Replay model differs from the evaluated model")
        torch.set_num_threads(1)
        self.model = PPO.load(self.model_path, device="cpu")
        self.robot, self.core = robot, {"single": ReplayCore, "multi": ReplayMultiCore, "surround": ReplaySurroundCore, "staggered": ReplayStaggeredCore, "randomized": ReplayStaggeredCore}[scenario_set](robot, keyboard)
        self.contract = self.model.rc_car_contract
        if self.contract.get("scenario_set", "single") != scenario_set:
            raise RuntimeError("Replay world and saved model task differ")
        self.env = RcCarGymEnv(self.core, "evaluation",
            action_interval_ms=self.contract["action_interval_ms"],
            reward_profile=self.contract["reward"], shaping_gamma=self.model.gamma, scenario_file=scenario_path(scenario_set), guard_profile=self.contract.get("guard_profile", "strict"))
        if scenario_set in ("staggered", "randomized") and self.contract.get("scenario_revision", 1) != self.env.scenarios.get("revision", 1):
            raise RuntimeError("Replay model and crossed-course revision differ")
        if scenario_set == "randomized" and self.contract.get("scenario_sha256") != hashlib.sha256(scenario_path(scenario_set).read_bytes()).hexdigest():
            raise RuntimeError("Randomized scenario contents differ from the trained contract")
        self.development = list(self.env.scenarios["evaluation"])
        self.additional = self.env.scenarios["heldout"] if scenario_set != "single" else LAYOUTS
        self.extra, self.index, self.active = False, 0, False
        self.reset()

    def selection(self):
        if self.extra:
            case, repeat = divmod(self.index, 3)
            return case, 50000 + case * 10 + repeat, f"Additional {case + 1}/{len(self.additional)} | noise {repeat + 1}/3"
        return self.index, 10000 + self.index, f"Development {self.index + 1}/{len(self.development)}"

    def reset(self):
        self.active = self.core.interruptible = False
        self.core._drive(0)
        self.env.scenarios["evaluation"] = self.additional if self.extra else self.development
        case, seed, _ = self.selection()
        self.obs, self.info = self.env.reset(seed=seed, options={"case_id": case})
        self.status, self.steps, self.action = "READY - press A", 0, 0
        self.show()

    def stop(self):
        self.active = self.core.interruptible = False
        self.core._drive(0)
        self.core.done, self.core.applied, self.core.reason = True, 0, "manual_stop"
        self.info = self.core._info()
        self.status = "STOPPED - A restarts from the beginning"
        self.show()

    def key(self, key):
        if key in (ord("S"), ord("0")):
            self.stop()
        elif key == ord("A") and not self.active:
            # Reset on start: time spent viewing cannot change seeded replay.
            self.reset()
            self.active, self.status = True, "RUNNING"
        elif key == ord("R"):
            self.reset()
        elif key in (ord("N"), ord("P")):
            self.index = (self.index + (1 if key == ord("N") else -1)) % (3 * len(self.additional) if self.extra else len(self.development))
            self.reset()
        elif key == ord("T"):
            self.extra, self.index = not self.extra, 0
            self.reset()
        elif key == ord("F") and self.failed_index is not None:
            self.extra, self.index = True, self.failed_index
            self.reset()
        self.show()

    def advance(self):
        if not self.active:
            self.core._drive(0)
            self.core._tick()
            return
        try:
            self.core.interruptible = True
            action, _ = self.model.predict(self.obs, deterministic=True)
            self.action = int(action)
            self.obs, _, terminal, truncated, self.info = self.env.step(self.action)
            self.steps += 1
            self.status = "BLOCKED REQUEST - waiting for next AI decision" if self.info.get("action_blocked") else "RUNNING"
            if terminal or truncated:
                self.active = False
                self.status = "GOAL - press A to replay" if self.info["is_success"] else "STOP: " + str(self.info["reason"])
                if self.contract.get("guard_profile") == "proximity_v2" and not self.info["is_success"]:
                    reason=self.info["reason"]
                    self.status=("EMERGENCY: close obstacle" if reason=="near_obstacle" else
                                 "FAULT STOP: sensor/link" if reason=="sensor" else
                                 "SIMULATION END: " + str(reason))
                print(f"{self.selection()[2]} seed={self.selection()[1]}: {self.info['reason']} ({self.steps} steps)", flush=True)
        except ManualStop:
            self.stop()
        finally:
            self.core.interruptible = False
        self.show()

    def show(self):
        label = self.selection()[2]
        if self.scenario_set != "single":
            label += f" | {len(self.core.obstacle_positions)} obstacles"
        if self.scenario_set in ("staggered", "randomized"):
            label += f" | {self.info['kind']} | goal x={self.env._goal():.2f} m"
        if self.scenario_set == "surround":
            label += f" | {self.info['layers']} rings | escape radius {self.env._goal():.2f} m"
        lines = [f"PPO REPLAY | {self.model.num_timesteps:,} training steps", label,
                 self.status, f"Step {self.steps} | output: {('STOP', 'FORWARD', 'LEFT', 'RIGHT')[self.core.applied]}",
                 "A start/replay   S stop   R reset", "N next   P previous   T change set" + ("   F stopped case" if self.failed_index is not None else ""),
                 "Click 3D view first. Pass all layers toward +X." if self.scenario_set in ("staggered", "randomized") else "Click 3D view first. Escape the outer ring." if self.scenario_set == "surround" else "Click the 3D view first. Green line = goal."]
        if self.contract.get("guard_profile", "strict") != "strict":
            lines[0] += " | SIMULATION STOP EXPERIMENT"
        color = 0x14803C if self.status.startswith("GOAL") else 0x202020
        self.robot.setLabel(0, "\n".join(lines), 0.02, 0.025, 0.035 if self.scenario_set in ("staggered", "randomized") else 0.055, color, 0, "Arial")

    def close(self):
        self.core.close()


def checks(replay):
    results = {"correct_steps": replay.model.num_timesteps == 99328,
               "correct_interval": replay.core.cfg["action_interval_ms"] == 224,
               "initial_stop": not replay.active and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())}
    before = {n: p.clone() for n, p in replay.model.policy.state_dict().items()}
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    first = (replay.steps, list(replay.core.car.getPosition()))
    results["development_goal"] = replay.info["reason"] == "goal" and first[0] == 23
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    results["seeded_replay"] = replay.steps == first[0] and np.allclose(replay.core.car.getPosition(), first[1], atol=1e-7)
    replay.key(ord("F"))
    results["case_change_stops"] = not replay.active and replay.selection()[1] == 50010
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    results["known_blocked_case"] = replay.info["reason"] == "blocked" and replay.steps == 8
    for _ in range(10):
        replay.advance()
    results["no_auto_restart"] = not replay.active and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())
    replay.key(ord("T"))
    replay.key(ord("A"))
    replay.advance()
    replay.core.pending.add(ord("S"))
    replay.advance()
    results["stop_inside_policy_step"] = not replay.active and replay.core.done and replay.core.reason == "manual_stop" and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())
    results["weights_unchanged"] = all(torch.equal(p, replay.model.policy.state_dict()[n]) for n, p in before.items())
    return {"passed": all(results.values()), "checks": results, "model": str(replay.model_path), "model_sha256": replay.model_sha256}
