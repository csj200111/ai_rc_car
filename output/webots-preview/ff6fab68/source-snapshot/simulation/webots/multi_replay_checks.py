"""Match visible multi playback to the saved frozen-policy evaluation."""
import numpy as np
import torch


def checks(replay, manifest):
    results = {"correct_model_steps": replay.model.num_timesteps == manifest["training_steps"],
               "correct_interval": replay.core.cfg["action_interval_ms"] == 224,
               "task_horizon": replay.env.episode_steps == manifest.get("episode_steps", 120),
               "initial_stop": not replay.active and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())}
    before = {n: p.clone() for n, p in replay.model.policy.state_dict().items()}
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    reference = manifest["development_reference"]
    results["matches_development"] = replay.info["reason"] == reference["reason"] and replay.steps == reference["steps"]
    first = (replay.steps, list(replay.core.car.getPosition()))
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    results["seeded_replay"] = replay.steps == first[0] and np.allclose(replay.core.car.getPosition(), first[1], atol=1e-7)
    replay.key(ord("F") if replay.failed_index is not None else ord("T"))
    reference = manifest["additional_reference"]
    results["case_change_stops"] = not replay.active and replay.selection()[1] == reference["seed"]
    replay.key(ord("A"))
    while replay.active:
        replay.advance()
    results["matches_additional"] = replay.info["reason"] == reference["reason"] and replay.steps == reference["steps"]
    for _ in range(10):
        replay.advance()
    results["no_auto_restart"] = not replay.active and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())
    replay.key(ord("T"))
    replay.key(ord("A"))
    replay.advance()
    replay.core.pending.add(ord("S"))
    replay.advance()
    results["manual_stop"] = not replay.active and replay.core.done and replay.core.reason == "manual_stop" and all(m.getAvailableTorque() == 0 for m in replay.core.motors.values())
    results["weights_unchanged"] = all(torch.equal(p, replay.model.policy.state_dict()[n]) for n, p in before.items())
    return {"passed": all(results.values()), "checks": results,
            "model": str(replay.model_path), "model_sha256": replay.model_sha256}
