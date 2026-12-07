"""Frozen-policy checks on additional layouts; no optimizer or training calls."""
from collections import Counter
import hashlib
import json
from pathlib import Path

import torch
from stable_baselines3 import PPO
from gym_environment import RcCarGymEnv

ROOT = Path(__file__).resolve().parent
# Fixed before this evaluation; distinct from search/train and development cases.
LAYOUTS = [[0.74, -0.03], [0.74, 0.03], [0.78, -0.15], [0.78, 0.15],
           [0.82, -0.11], [0.82, 0.11], [0.90, -0.05], [0.90, 0.05],
           [0.98, -0.14], [0.98, 0.14], [1.02, -0.02], [1.02, 0.02]]


def run(core, model_path, report):
    torch.set_num_threads(1)
    model = PPO.load(model_path, device="cpu")
    before = {name: value.clone() for name, value in model.policy.state_dict().items()}
    steps_before = model.num_timesteps
    contract = getattr(model, "rc_car_contract", {})
    env = RcCarGymEnv(core, "evaluation",
        action_interval_ms=contract.get("action_interval_ms", 112),
        reward_profile=contract.get("reward", "world_x_progress_v1"), shaping_gamma=model.gamma)
    existing = env.scenarios["train"] + env.scenarios["evaluation"]
    assert not set(map(tuple, LAYOUTS)) & set(map(tuple, existing))
    env.scenarios["evaluation"] = LAYOUTS
    episodes = []
    for case_id in range(len(LAYOUTS)):
        for repeat in range(3):
            seed = 50000 + case_id * 10 + repeat
            obs, _ = env.reset(seed=seed, options={"case_id": case_id})
            actions, coverage, score = Counter(), set(), 0.0
            for step in range(env.episode_steps):
                action, _ = model.predict(obs, deterministic=True)
                actions[int(action)] += 1
                obs, reward, terminal, truncated, info = env.step(int(action))
                score += reward
                coverage.update(info["ir_response_coverage"])
                if terminal or truncated:
                    break
            episodes.append({"case_id": case_id, "layout": LAYOUTS[case_id], "seed": seed,
                "steps": step + 1, "reason": info["reason"], "success": info["is_success"],
                "return": score, "actions": dict(actions), "coverage": sorted(coverage),
                "final_position_m": list(core.car.getPosition()), "stop": info["stop_diagnostic"]})
            (report.parent / "evaluation-progress.json").write_text(json.dumps({
                "completed": len(episodes), "total": len(LAYOUTS) * 3,
                "successes": sum(e["success"] for e in episodes)}), encoding="utf-8")
    unchanged = all(torch.equal(value, model.policy.state_dict()[name]) for name, value in before.items())
    files = [ROOT / name for name in ("policy_evaluation.py", "gym_environment.py", "learning_environment.py",
             "task_reward.py", "training_scenarios.json", "environment_config.json", "vehicle.json", "ir_profile.json",
             "firmware_bridge.py", "firmware_bridge.c", "ir_response.py")]
    files += [ROOT.parents[1] / "tc275" / name for name in
              ("SensorCanProtocol.h", "ObstacleMonitor.h", "AvoidancePolicy.h", "DriveControl.h")]
    return {"passed": unchanged and model.num_timesteps == steps_before,
        "checks": {"weights_unchanged": unchanged, "no_training_steps": model.num_timesteps == steps_before,
                   "disjoint_layouts": True},
        "model": str(model_path), "model_sha256": hashlib.sha256(Path(model_path).read_bytes()).hexdigest(),
        "training_steps": model.num_timesteps, "training_contract": contract,
        "successes": sum(e["success"] for e in episodes), "episodes": len(episodes),
        "reasons": dict(Counter(e["reason"] for e in episodes)), "heldout_evaluation": episodes,
        "source_sha256": {p.relative_to(ROOT.parents[1]).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
        "training_ready_for_real_car": False,
        "note": "12 additional fixed box positions x 3 sensor noise seeds, no training. Shared geometry and limited sensor/dynamics assumptions; not real-world qualification."}
