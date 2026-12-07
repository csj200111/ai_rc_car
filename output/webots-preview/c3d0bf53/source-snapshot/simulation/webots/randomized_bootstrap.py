"""Wider-clearance training demonstrations; heldout layouts never train weights."""
import json
import math
import numpy as np
import torch
from staggered_geometry import path_to_exit


def warm_start(model, env, folder):
    if env.split != "train":
        raise ValueError("Training split required")
    rows, records = [], []
    for case_id, case in enumerate(env.scenarios["train"]):
        mirror = case.get("mirror", 1)
        canonical = [[x, mirror*y, mirror*a, w] for x, y, a, w in case["boxes"]]
        path = [[x, mirror*y] for x, y in path_to_exit(canonical, padding=.29)] if canonical else []
        for repeat in range(3):
            seed = 180000 + case_id*10 + repeat
            obs, _ = env.reset(seed=seed, options={"case_id": case_id})
            episode = []
            for step in range(env.episode_steps):
                action = 1
                if path:
                    p, m = env.core.car.getPosition(), env.core.car.getOrientation()
                    yaw = math.atan2(m[3], m[0])
                    nearest = min(range(len(path)), key=lambda i: math.hypot(p[0]-path[i][0], p[1]-path[i][1]))
                    target = path[min(len(path)-1, nearest+3)]
                    error = math.atan2(math.sin(math.atan2(target[1]-p[1], target[0]-p[0])-yaw),
                                       math.cos(math.atan2(target[1]-p[1], target[0]-p[0])-yaw))
                    action = 1 if abs(error) < math.radians(10) else 2 if error > 0 else 3
                episode.append((obs.copy(), action, 3.0 if not path else 1.0))
                obs, _, terminal, truncated, info = env.step(action)
                if terminal or truncated:
                    break
            # Learn only completed safe demonstrations, not bad final approaches.
            if info["is_success"]:
                rows.extend(episode)
            records.append(dict(case_id=case_id, seed=seed, reason=info["reason"], complete=info["is_success"], steps=step+1))
        (folder/"bootstrap-progress.json").write_text(json.dumps(dict(completed_cases=case_id+1, total_cases=len(env.scenarios["train"]), samples=len(rows))))
    if not rows or sum(r["complete"] for r in records if r["case_id"] < 16) < 6:
        raise RuntimeError("Insufficient successful obstacle demonstrations")
    obs = torch.as_tensor(np.asarray([r[0] for r in rows]), device=model.device)
    actions = torch.as_tensor([r[1] for r in rows], device=model.device)
    weights = torch.as_tensor([r[2] for r in rows], device=model.device)
    counts = torch.bincount(actions, minlength=4).float()
    weights /= counts.clamp(min=1)[actions]; weights /= weights.mean()
    actor = list(model.policy.mlp_extractor.policy_net.parameters()) + list(model.policy.action_net.parameters())
    critic = list(model.policy.mlp_extractor.value_net.parameters()) + list(model.policy.value_net.parameters())
    before = [p.detach().clone() for p in critic]
    optimizer = torch.optim.Adam(actor, lr=.001)
    for _ in range(900):
        loss = -(model.policy.get_distribution(obs).log_prob(actions)*weights).mean()
        optimizer.zero_grad(); loss.backward(); torch.nn.utils.clip_grad_norm_(actor, 1); optimizer.step()
    assert all(torch.equal(a, b) for a, b in zip(before, critic))
    model.policy.optimizer.state.clear()
    np.savez_compressed(folder/"bootstrap-data.npz", observations=obs.cpu().numpy(), actions=actions.cpu().numpy())
    result = dict(samples=len(rows), action_counts=counts.tolist(), complete_demos=sum(r["complete"] for r in records),
                  total_demos=len(records), records=records, critic_unchanged=True,
                  method="train_only_29cm_centre_clearance_completed_trajectories")
    (folder/"bootstrap-summary.json").write_text(json.dumps(result, indent=2))
    return result
