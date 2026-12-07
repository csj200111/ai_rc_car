"""Train-layout-only successful action search, then supervised actor warm start.

Search and world-coordinate rewards are offline data collection. Deployed
observations remain the same 19 sensor/action values; no plan is run by PPO.
"""
from collections import Counter
import json

import numpy as np
import torch


def rollout(env, case_id, seed, forward, turn, duration, gamma):
    obs, _ = env.reset(seed=seed, options={"case_id": case_id})
    samples, score = [], 0.0
    for step in range(env.episode_steps):
        action = 1 if step < forward or step >= forward + duration else turn
        samples.append((obs.copy(), action))
        obs, reward, terminal, truncated, info = env.step(action)
        score += gamma ** step * reward
        if terminal or truncated:
            return samples, {"case_id": case_id, "seed": seed, "forward": forward,
                "turn": turn, "duration": duration, "steps": step + 1,
                "reason": info["reason"], "discounted_return": score}
    raise AssertionError("Task did not stop at its horizon")


def collect(env, folder, gamma):
    if env.split != "train":
        raise ValueError("Bootstrap may only use training layouts")
    search, selected, train, heldout = [], [], [], []
    for case_id in range(len(env.scenarios["train"])):
        candidates = []
        for forward in (0, 1, 2):
            for turn in (2, 3):
                for duration in (2, 3, 4, 5, 6):
                    rows, result = rollout(env, case_id, 20000 + case_id,
                                           forward, turn, duration, gamma)
                    search.append(result)
                    if result["reason"] == "goal":
                        candidates.append((result, rows))
        # Retain at most three fast successful paths per training layout.
        candidates.sort(key=lambda item: item[0]["discounted_return"], reverse=True)
        for result, rows in candidates[:3]:
            train.extend(rows)
            selected.append(result)
            for offset in (1000, 2000, 3000):
                extra, outcome = rollout(env, case_id, result["seed"] + offset,
                    result["forward"], result["turn"], result["duration"], gamma)
                search.append(outcome)
                if outcome["reason"] == "goal":
                    (heldout if offset == 3000 else train).extend(extra)
        (folder / "bootstrap-progress.json").write_text(json.dumps({
            "phase": "collecting", "completed_cases": case_id + 1,
            "attempts": len(search), "successful_paths": len(selected),
            "train_samples": len(train), "heldout_samples": len(heldout)}, indent=2), encoding="utf-8")
    report = {"method": "successful_train_layout_action_search_v1",
              "selected": selected, "attempts": search,
              "reasons": dict(Counter(r["reason"] for r in search)),
              "train_samples": len(train), "heldout_samples": len(heldout),
              "note": "Heldout noise seeds share training layouts and selected plans; not driving validation."}
    (folder / "bootstrap-search.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    if not train or not heldout:
        raise RuntimeError("No successful bootstrap data; inspect bootstrap-search.json")
    arrays = {}
    for label, rows in (("train", train), ("heldout", heldout)):
        arrays[label + "_obs"] = np.asarray([r[0] for r in rows], dtype=np.float32)
        arrays[label + "_actions"] = np.asarray([r[1] for r in rows], dtype=np.int64)
    np.savez_compressed(folder / "bootstrap-data.npz", **arrays)
    return arrays, report


def warm_start(model, env, folder):
    arrays, report = collect(env, folder, model.gamma)
    obs = torch.as_tensor(arrays["train_obs"], device=model.device)
    actions = torch.as_tensor(arrays["train_actions"], device=model.device)
    counts = torch.bincount(actions, minlength=4).float()
    sample_weights = (1 / counts.clamp(min=1))[actions]
    sample_weights /= sample_weights.mean()
    actor = list(model.policy.mlp_extractor.policy_net.parameters()) + list(model.policy.action_net.parameters())
    critic = list(model.policy.mlp_extractor.value_net.parameters()) + list(model.policy.value_net.parameters())
    critic_before = [p.detach().clone() for p in critic]
    optimizer = torch.optim.Adam(actor, lr=0.003)

    def accuracy(split):
        with torch.no_grad():
            x = torch.as_tensor(arrays[split + "_obs"], device=model.device)
            predicted = model.policy.get_distribution(x).get_actions(deterministic=True)
            y = torch.as_tensor(arrays[split + "_actions"], device=model.device)
            return float((predicted == y).float().mean())

    before = accuracy("train")
    for _ in range(800):
        distribution = model.policy.get_distribution(obs)
        loss = -(distribution.log_prob(actions) * sample_weights).mean()
        optimizer.zero_grad()
        loss.backward()
        torch.nn.utils.clip_grad_norm_(actor, 1.0)
        optimizer.step()
    assert all(torch.equal(a, b) for a, b in zip(critic_before, critic))
    # The actor changed outside PPO; discard stale Adam moments, not weights.
    model.policy.optimizer.state.clear()
    summary = {"method": report["method"], "selected_paths": len(report["selected"]),
               "search_reasons": report["reasons"], "train_samples": len(obs),
               "heldout_samples": len(arrays["heldout_obs"]), "epochs": 800,
               "action_counts": counts.tolist(), "train_accuracy_before": before,
               "train_accuracy_after": accuracy("train"), "heldout_accuracy": accuracy("heldout"),
               "critic_unchanged": True, "ppo_optimizer_moments_reset": True}
    (folder / "bootstrap-summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary
