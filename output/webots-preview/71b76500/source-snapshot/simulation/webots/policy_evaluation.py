"""Frozen-policy checks on additional layouts; no optimizer or training calls."""
from collections import Counter
import hashlib
import json
from pathlib import Path

import numpy as np
import torch
from stable_baselines3 import PPO
from gym_environment import RcCarGymEnv
from scenario_sets import scenario_path

ROOT = Path(__file__).resolve().parent
# Fixed before this evaluation; distinct from search/train and development cases.
LAYOUTS = [[0.74, -0.03], [0.74, 0.03], [0.78, -0.15], [0.78, 0.15],
           [0.82, -0.11], [0.82, 0.11], [0.90, -0.05], [0.90, 0.05],
           [0.98, -0.14], [0.98, 0.14], [1.02, -0.02], [1.02, 0.02]]


def run(core, model_path, report, scenario_set="single", development=False, guard_profile=None):
    torch.set_num_threads(1)
    model = PPO.load(model_path, device="cpu")
    before = {name: value.clone() for name, value in model.policy.state_dict().items()}
    steps_before = model.num_timesteps
    contract = getattr(model, "rc_car_contract", {})
    guard_name = guard_profile or contract.get("guard_profile", "strict")
    env = RcCarGymEnv(core, "evaluation",
        action_interval_ms=contract.get("action_interval_ms", 112),
        reward_profile=contract.get("reward", "world_x_progress_v1"), shaping_gamma=model.gamma, scenario_file=scenario_path(scenario_set), guard_profile=guard_name)
    layouts = env.scenarios["evaluation"] if development else (env.scenarios["heldout"] if scenario_set != "single" else LAYOUTS)
    existing = env.scenarios["train"] + ([] if development else env.scenarios["evaluation"])
    assert not {json.dumps(p) for p in layouts} & {json.dumps(p) for p in existing}
    env.scenarios["evaluation"] = layouts
    episodes = []
    observations, requested_actions = [], []
    repeats = 1 if development else 3
    for case_id in range(len(layouts)):
        for repeat in range(repeats):
            seed = 10000 + case_id if development else 50000 + case_id * 10 + repeat
            obs, _ = env.reset(seed=seed, options={"case_id": case_id})
            actions, coverage, score = Counter(), set(), 0.0
            first_actions = []
            minimum_sensor_distance = [float("inf")]*3
            for step in range(env.episode_steps):
                observations.append(obs.copy())
                action, _ = model.predict(obs, deterministic=True)
                requested_actions.append(int(action))
                actions[int(action)] += 1
                if len(first_actions) < 8: first_actions.append(int(action))
                obs, reward, terminal, truncated, info = env.step(int(action))
                score += reward
                for ch, distance in enumerate(core.sensor_distances):
                    if distance is not None:
                        minimum_sensor_distance[ch] = min(minimum_sensor_distance[ch], distance)
                coverage.update(info["ir_response_coverage"])
                if terminal or truncated:
                    break
            episodes.append({"case_id": case_id, "layout": layouts[case_id], "seed": seed,
                "kind": info.get("kind"), "first_actions": first_actions, "layers": info.get("layers"), "blocked_requests": info.get("blocked_requests", 0), "goal_distance_m": env._goal(),
                "steps": step + 1, "reason": info["reason"], "success": info["is_success"],
                "return": score, "actions": dict(actions), "coverage": sorted(coverage),
                "minimum_sensor_distance_m": minimum_sensor_distance, "final_position_m": list(core.car.getPosition()), "stop": info["stop_diagnostic"]})
            (report.parent / "evaluation-progress.json").write_text(json.dumps({
                "completed": len(episodes), "total": len(layouts) * repeats,
                "successes": sum(e["success"] for e in episodes)}), encoding="utf-8")
    np.savez_compressed(report.parent / "observations.npz", observations=np.asarray(observations), actions=np.asarray(requested_actions))
    unchanged = all(torch.equal(value, model.policy.state_dict()[name]) for name, value in before.items())
    files = [ROOT / name for name in ("policy_evaluation.py", "gym_environment.py", "learning_environment.py", "worlds/rc_car.wbt", "worlds/rc_car_multi.wbt",
             "task_reward.py", "guard_profiles.py", "training_scenarios.json", "multi_scenarios.json", "multi_environment.py", "surround_scenarios.json", "surround_environment.py", "generate_surround.py", "worlds/rc_car_surround.wbt", "staggered_geometry.py", "staggered_environment.py", "staggered_scenarios.json", "generate_staggered.py", "staggered_bootstrap.py", "worlds/rc_car_staggered.wbt", "scenario_sets.py", "environment_config.json", "vehicle.json", "ir_profile.json",
             "firmware_bridge.py", "firmware_bridge.c", "ir_response.py")]
    if scenario_set == "randomized":
        files += [ROOT / n for n in ("randomized_scenarios.json", "generate_randomized.py", "worlds/rc_car_randomized.wbt")]
    files += [ROOT.parents[1] / "tc275" / name for name in
              ("SensorCanProtocol.h", "ObstacleMonitor.h", "AvoidancePolicy.h", "DriveControl.h")]
    return {"passed": unchanged and model.num_timesteps == steps_before,
        "checks": {"weights_unchanged": unchanged, "no_training_steps": model.num_timesteps == steps_before,
                   "disjoint_layouts": True},
        "model": str(model_path), "model_sha256": hashlib.sha256(Path(model_path).read_bytes()).hexdigest(),
        "scenario_set": scenario_set, "split": "development" if development else "heldout", "training_steps": model.num_timesteps, "training_contract": contract,
        "evaluation_contract": {"scenario_set": scenario_set, "scenario_revision": env.scenarios.get("revision", 1), "guard_profile": guard_name, "goal_x_m": env.scenarios["goal_x_m"],
            "goal_mode": env.scenarios.get("goal_mode", "x_progress"), "goal_radius_margin_m": env.scenarios.get("goal_radius_margin_m"),
            "episode_steps": env.episode_steps, "action_interval_ms": env.action_interval_ms},
        "successes": sum(e["success"] for e in episodes), "episodes": len(episodes),
        "reasons": dict(Counter(e["reason"] for e in episodes)), "heldout_evaluation": episodes,
        "source_sha256": {p.relative_to(ROOT.parents[1]).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
        "training_ready_for_real_car": False,
        "note": f"{len(layouts)} fixed layouts x {repeats} sensor noise seeds, no training. Shared geometry and limited sensor/dynamics assumptions; not real-world qualification."}
