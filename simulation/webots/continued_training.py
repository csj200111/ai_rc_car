"""Headless PPO continuation with episode records and bounded checkpoints."""
from collections import Counter, deque
import hashlib
import importlib.metadata
import json
from pathlib import Path
import time

import torch
from stable_baselines3 import PPO
from stable_baselines3.common.callbacks import BaseCallback
from gym_environment import RcCarGymEnv
from scenario_sets import scenario_path

ROOT = Path(__file__).resolve().parent


class TrainingLog(BaseCallback):
    def __init__(self, folder, start, additional):
        super().__init__()
        self.folder, self.start, self.additional = folder, start, additional
        self.clock = time.monotonic()
        self.score, self.length, self.count, self.successes = 0.0, 0, 0, 0
        self.blocked_requests = 0
        self.recent = deque(maxlen=100)
        self.reasons, self.requests, self.applied = Counter(), Counter(), Counter()
        self.next_checkpoint = start + 8192

    def status(self, phase):
        data = {"phase": phase, "steps": self.num_timesteps, "initial_steps": self.start,
                "additional_steps": self.additional, "episodes": self.count,
                "successes": self.successes, "blocked_requests": self.blocked_requests, "reasons": dict(self.reasons),
                "requested_actions": dict(self.requests), "applied_actions": dict(self.applied),
                "recent100_mean_return": sum(self.recent) / len(self.recent) if self.recent else None,
                "elapsed_s": round(time.monotonic() - self.clock, 1)}
        temp = self.folder / "progress.tmp"
        temp.write_text(json.dumps(data, indent=2), encoding="utf-8")
        temp.replace(self.folder / "progress.json")
        return data

    def _on_rollout_start(self):
        # Previous rollout's optimizer update is complete at this hook.
        if self.num_timesteps >= self.next_checkpoint:
            self.model.save(self.folder / f"checkpoint-{self.num_timesteps}.zip")
            self.next_checkpoint += 8192

    def _on_step(self):
        info = self.locals["infos"][0]
        self.score += float(self.locals["rewards"][0])
        self.length += 1
        self.requests[int(self.locals["actions"][0])] += 1
        self.applied[info["applied_action"]] += 1
        self.blocked_requests += int(info.get("action_blocked", False))
        if self.locals["dones"][0]:
            self.count += 1
            self.successes += int(info.get("is_success", False))
            self.reasons[info["reason"]] += 1
            self.recent.append(self.score)
            row = dict(episode=self.count, steps=self.num_timesteps, length=self.length,
                       reward=self.score, reason=info["reason"], case_id=info["case_id"],
                       layers=info.get("layers"), blocked_requests=info.get("blocked_requests", 0))
            with (self.folder / "episodes.jsonl").open("a", encoding="utf-8") as stream:
                stream.write(json.dumps(row) + "\n")
            self.score, self.length = 0.0, 0
        if self.num_timesteps % 128 == 0:
            self.status("training")
        return True


def run(core, report, resume, steps, evaluate, *, action_interval_ms=None, entropy_coef=None, reward_profile=None, bootstrap=False, scenario_set="single", guard_profile=None):
    torch.set_num_threads(1)
    model = PPO.load(resume, device="cpu", seed=20261205)
    inherited = getattr(model, "rc_car_contract", {})
    interval = action_interval_ms or inherited.get("action_interval_ms", core.cfg["action_interval_ms"])
    reward_name = reward_profile or inherited.get("reward", "world_x_progress_v1")
    guard_name = guard_profile or inherited.get("guard_profile", "strict")
    env = RcCarGymEnv(core, "train", action_interval_ms=interval,
                     reward_profile=reward_name, shaping_gamma=model.gamma, scenario_file=scenario_path(scenario_set), guard_profile=guard_name)
    model.set_env(env)
    if entropy_coef is not None:
        model.ent_coef = entropy_coef
    contract = {"scenario_set": scenario_set, "scenario_revision": env.scenarios.get("revision", 1), "scenario_sha256": hashlib.sha256(scenario_path(scenario_set).read_bytes()).hexdigest(), "guard_profile": guard_name, "action_interval_ms": interval, "episode_steps": env.episode_steps,
                "episode_duration_ms": interval * env.episode_steps,
                "entropy_coef": model.ent_coef, "settle_ms": core.bridge.settle_ms,
                "turn_limit_ms": core.bridge.turn_limit_ms, "turn_limit_enabled": guard_name != "proximity_v2", "reward": reward_name,
                "shaping_gamma": model.gamma, "goal_mode": env.scenarios.get("goal_mode", "x_progress"),
                "goal_radius_margin_m": env.scenarios.get("goal_radius_margin_m")}
    model.rc_car_contract = contract
    (report.parent / "training-contract.json").write_text(json.dumps(contract, indent=2), encoding="utf-8")
    # Same-condition before/after evaluation; never used to select actions or updates.
    evaluation = RcCarGymEnv(core, "evaluation", action_interval_ms=interval,
                              reward_profile=reward_name, shaping_gamma=model.gamma, scenario_file=scenario_path(scenario_set), guard_profile=guard_name)
    initial_evaluation = evaluate(evaluation, model)
    (report.parent / "initial-evaluation.json").write_text(json.dumps(initial_evaluation, indent=2), encoding="utf-8")
    initial_steps = model.num_timesteps
    before = [p.detach().clone() for p in model.policy.parameters()]
    bootstrap_summary, bootstrap_evaluation = None, None
    optimizer_reset = (reward_name != inherited.get("reward", "world_x_progress_v1") or
                       contract["goal_mode"] != inherited.get("goal_mode", "x_progress") or
                       guard_name != inherited.get("guard_profile", "strict"))
    if optimizer_reset:
        model.policy.optimizer.state.clear()
    if bootstrap:
        if scenario_set == "randomized":
            from randomized_bootstrap import warm_start
        elif scenario_set == "staggered":
            from staggered_bootstrap import warm_start
        else:
            from search_bootstrap import warm_start
        bootstrap_summary = warm_start(model, env, report.parent)
        model.save(report.parent / "ppo-bootstrap.zip")
        bootstrap_evaluation = evaluate(evaluation, model)
        optimizer_reset = True
    log = TrainingLog(report.parent, initial_steps, steps)
    model.learn(total_timesteps=steps, reset_num_timesteps=False, callback=log)
    training_summary = log.status("evaluating")
    core._drive(0)
    model_path = report.parent / "ppo-continued.zip"
    model.save(model_path)
    loaded = PPO.load(model_path, device="cpu")
    checks = {
        "weights_changed": any(not torch.equal(a, b) for a, b in zip(before, model.policy.parameters())),
        "finite_weights": all(torch.isfinite(p).all().item() for p in model.policy.parameters()),
        "save_load_equal": all(torch.equal(value, loaded.policy.state_dict()[name]) for name, value in model.policy.state_dict().items()),
        "step_count": model.num_timesteps == initial_steps + steps,
        "contract_saved": loaded.rc_car_contract == contract,
    }
    evaluation = RcCarGymEnv(core, "evaluation", action_interval_ms=interval,
                              reward_profile=reward_name, shaping_gamma=model.gamma, scenario_file=scenario_path(scenario_set), guard_profile=guard_name)
    learned = evaluate(evaluation, loaded)
    baseline = evaluate(evaluation)
    log.status("complete")
    files = [ROOT / name for name in ("vehicle.json", "environment_config.json", "ir_profile.json", "worlds/rc_car.wbt", "worlds/rc_car_multi.wbt",
             "training_scenarios.json", "multi_scenarios.json", "multi_environment.py", "surround_scenarios.json", "surround_environment.py", "generate_surround.py", "worlds/rc_car_surround.wbt", "staggered_geometry.py", "staggered_environment.py", "staggered_scenarios.json", "generate_staggered.py", "staggered_bootstrap.py", "worlds/rc_car_staggered.wbt", "scenario_sets.py", "gym_environment.py", "learning_environment.py", "ir_response.py",
             "continued_training.py", "task_reward.py", "guard_profiles.py", "search_bootstrap.py", "requirements-learning.lock.txt", "firmware_bridge.c", "firmware_bridge.py",
             "controllers/rc_car_train/rc_car_train.py")]
    if scenario_set == "randomized":
        files += [ROOT / n for n in ("randomized_scenarios.json", "generate_randomized.py", "randomized_bootstrap.py", "worlds/rc_car_randomized.wbt")]
    files += [ROOT.parents[1] / "tc275" / name for name in
              ("SensorCanProtocol.h", "ObstacleMonitor.h", "AvoidancePolicy.h", "DriveControl.h")]
    return {"passed": all(checks.values()), "checks": checks,
            "training_contract": contract, "initial_evaluation": initial_evaluation,
            "bootstrap": bootstrap_summary, "bootstrap_evaluation": bootstrap_evaluation,
            "ppo_optimizer_moments_reset": optimizer_reset,
            "initial_steps": initial_steps, "additional_steps": steps, "training_steps": model.num_timesteps,
            "resume_model": str(resume), "resume_sha256": hashlib.sha256(Path(resume).read_bytes()).hexdigest(),
            "model": str(model_path), "device": "cpu", "seed": 20261205,
            "versions": {name: importlib.metadata.version(name) for name in ("torch", "gymnasium", "stable-baselines3", "numpy")},
            "source_sha256": {p.relative_to(ROOT.parents[1]).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
            "training_summary": training_summary, "learned_evaluation": learned, "b7_evaluation": baseline,
            "training_ready_for_real_car": False,
            "note": "Weights continuation with explicitly recorded optimizer resets and freshly seeded simulation episodes; not bitwise continuation of the prior random stream. Pipeline pass is separate from driving success. Development evaluation only."}
