"""Bounded PPO pipeline verification in simulation; no deployable policy claim."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from controller import Supervisor
import numpy as np
import torch
from stable_baselines3 import PPO
from stable_baselines3.common.env_checker import check_env
from gymnasium.utils.env_checker import check_env as gym_check_env
from gym_environment import RcCarGymEnv
from learning_environment import RcCarEnvironment


def evaluate(env, model=None):
    episodes = []
    for case_id in range(len(env.scenarios["evaluation"])):
        obs, _ = env.reset(seed=10000 + case_id, options={"case_id": case_id})
        total, steps, coverage = 0.0, 0, set()
        while True:
            if model is None:
                # Baseline selects at each 16 ms tick in the core, not at PPO rate.
                obs, reward, terminated, truncated, info = env.step_baseline()
            else:
                action, _ = model.predict(obs, deterministic=True)
                obs, reward, terminated, truncated, info = env.step(int(action))
            total += reward
            steps += 1
            coverage.update(info["ir_response_coverage"])
            if terminated or truncated:
                break
        episodes.append({"case_id": case_id, "reason": info["reason"], "steps": steps,
                         "success": info["reason"] == "goal", "return": total, "final_x_m": env.core.car.getPosition()[0],
                         "coverage": sorted(coverage), "stop": info["stop_diagnostic"]})
    return {"successes": sum(e["success"] for e in episodes), "episodes": episodes}


def run(core, report):
    torch.set_num_threads(1)
    env = RcCarGymEnv(core)
    check_env(env, warn=True)
    repeated = []
    for _ in range(2):
        env.reset(seed=123)
        start = list(core.car.getPosition())
        _, reward, terminal, truncated, info = env.step(0)
        repeated.append({"start": start, "end": list(core.car.getPosition()), "reward": reward, "info": info})
    (report.parent / "reset-replay.json").write_text(json.dumps(repeated, indent=2), encoding="utf-8")
    gym_check_env(env, skip_render_check=True)
    model = PPO("MlpPolicy", env, seed=20261205, device="cpu", n_steps=128,
                batch_size=64, n_epochs=4, learning_rate=0.0003,
                policy_kwargs={"net_arch": {"pi": [32, 32], "vf": [32, 32]}}, verbose=0)
    before = [p.detach().clone() for p in model.policy.parameters()]
    model.learn(total_timesteps=1024)
    changed = any(not torch.equal(a, b) for a, b in zip(before, model.policy.parameters()))
    model_path = report.parent / "ppo-pipeline-smoke.zip"
    model.save(model_path)
    loaded = PPO.load(model_path, device="cpu")
    obs, _ = env.reset(seed=77)
    reload_equal = all(torch.equal(value, loaded.policy.state_dict()[name])
                       for name, value in model.policy.state_dict().items())
    reload_equal = reload_equal and np.array_equal(model.predict(obs, deterministic=True)[0], loaded.predict(obs, deterministic=True)[0])
    finite_weights = all(torch.isfinite(p).all().item() for p in model.policy.parameters())
    evaluation = RcCarGymEnv(core, split="evaluation")
    learned = evaluate(evaluation, loaded)
    baseline = evaluate(evaluation)
    source_files = [ROOT / name for name in ("vehicle.json", "environment_config.json", "ir_profile.json",
                    "training_scenarios.json", "gym_environment.py", "learning_environment.py", "ir_response.py",
                    "requirements-learning.lock.txt", "firmware_bridge.c", "firmware_bridge.py",
                    "controllers/rc_car_train/rc_car_train.py")]
    source_files += [ROOT.parents[1] / "tc275" / name for name in
                     ("SensorCanProtocol.h", "ObstacleMonitor.h", "AvoidancePolicy.h", "DriveControl.h")]
    provenance = {p.relative_to(ROOT.parents[1]).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in source_files}
    return {"passed": changed and reload_equal and finite_weights, "checks": {"sb3_env_checker": True,
            "gymnasium_env_checker": True, "weights_updated": changed, "finite_weights": finite_weights, "save_load_weights_and_action_equal": reload_equal},
            "training_steps": model.num_timesteps, "device": "cpu", "seed": 20261205,
            "source_sha256": provenance, "policy_layers": [19, 32, 32, 4],
            "versions": {name: importlib.metadata.version(name) for name in ("torch", "gymnasium", "stable-baselines3", "numpy")},
            "model": str(model_path), "learned_evaluation": learned, "b7_evaluation": baseline,
            "training_ready_for_real_car": False,
            "note": "1024-step pipeline smoke only; success is not required for pipeline pass. Fixed development split, not final evaluation."}


parser = argparse.ArgumentParser()
mode = parser.add_mutually_exclusive_group(required=True)
mode.add_argument("--smoke", type=Path)
mode.add_argument("--continue-training", type=Path, metavar="REPORT")
mode.add_argument("--evaluate-only", type=Path, metavar="REPORT")
mode.add_argument("--environment-check", type=Path)
parser.add_argument("--scenario-set", choices=("single", "multi", "surround", "staggered", "randomized"), default="single")
parser.add_argument("--development", action="store_true")
parser.add_argument("--resume", type=Path)
parser.add_argument("--steps", type=int, default=32768)
parser.add_argument("--action-interval-ms", type=int, choices=(112, 224))
parser.add_argument("--entropy-coef", type=float)
parser.add_argument("--reward-profile", choices=("world_x_progress_v1", "potential_v2", "navigation_v3", "clearance_v4"))
parser.add_argument("--bootstrap", action="store_true")
parser.add_argument("--guard-profile", choices=("strict", "clearance_v1", "proximity_v2"))
args = parser.parse_args()
if args.entropy_coef is not None and not 0 <= args.entropy_coef <= 0.1:
    parser.error("Entropy coefficient must be finite and between 0 and 0.1")
report = args.smoke or args.continue_training or args.evaluate_only or args.environment_check
if args.evaluate_only and (not args.resume or not args.resume.is_file()):
    parser.error("Evaluation requires an existing --resume model")
if args.continue_training and (not args.resume or not args.resume.is_file() or args.steps < 128 or args.steps % 128):
    parser.error("Continuation needs an existing --resume model and steps divisible by 128")
robot = Supervisor()
core = None
try:
    if args.scenario_set in ("staggered", "randomized"):
        from staggered_environment import StaggeredEnvironment
        core = StaggeredEnvironment(robot)
    elif args.scenario_set == "surround":
        from surround_environment import SurroundEnvironment
        core = SurroundEnvironment(robot)
    elif args.scenario_set == "multi":
        from multi_environment import MultiObstacleEnvironment
        core = MultiObstacleEnvironment(robot)
    else:
        core = RcCarEnvironment(robot)
    if args.environment_check:
        if args.scenario_set == "randomized":
            from test_randomized import integration_checks
        elif args.scenario_set == "staggered":
            from test_staggered import integration_checks
        elif args.scenario_set == "surround":
            from test_surround_environment import integration_checks
        else:
            from test_multi_environment import integration_checks
        result = integration_checks(core)
    elif args.evaluate_only:
        from policy_evaluation import run as evaluate_run
        result = evaluate_run(core, args.resume, report, args.scenario_set, args.development, args.guard_profile)
    elif args.continue_training:
        from continued_training import run as continue_run
        result = continue_run(core, report, args.resume, args.steps, evaluate,
                              action_interval_ms=args.action_interval_ms, entropy_coef=args.entropy_coef,
                              reward_profile=args.reward_profile, bootstrap=args.bootstrap, scenario_set=args.scenario_set, guard_profile=args.guard_profile)
    else:
        result = run(core, report)
except Exception as exc:
    import traceback
    traceback.print_exc()
    result = {"passed": False, "error": repr(exc)}
finally:
    if core is not None:
        core.close()
report.write_text(json.dumps(result, indent=2), encoding="utf-8")
robot.simulationQuit(0 if result["passed"] else 1)
