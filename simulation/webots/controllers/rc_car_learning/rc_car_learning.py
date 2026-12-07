"""Interactive B7 reference demo and environment checks. This is NOT learned AI."""
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from controller import Supervisor
from learning_environment import RcCarEnvironment


def checks(env):
    results = {}
    obs, info = env.reset(7)
    layout = info["obstacle_xy"]
    results["observation_19_finite"] = len(obs) == 19 and all(math.isfinite(v) and 0 <= v <= 1 for v in obs)
    results["initial_stop"] = all(m.getAvailableTorque() == 0 for m in env.motors.values())
    trace = []
    for _ in range(12):
        obs, _, terminal, truncated, info = env.step(1)
        trace.append(obs)
        if terminal or truncated:
            break
    results["forward"] = env.car.getPosition()[0] > 0.05
    env.reset(7)
    trace2 = [env.step(1)[0] for _ in range(len(trace))]
    results["seeded_replay"] = trace == trace2 and env.obstacle_xy == layout
    for fault, name in (({"invalid_channels": [1]}, "invalid_sensor"),
                        ({"drop_channels": [0, 1, 2]}, "stale_sensor"),
                        ({"link": False}, "link_down"),
                        ({"raw_values": [150, 500, 500]}, "hard_near")):
        env.reset(7)
        for _ in range(10):
            _, _, terminal, _, info = env.step(1, fault)
            if terminal:
                break
        results[name] = terminal and info["applied_action"] == 0 and all(m.getAvailableTorque() == 0 for m in env.motors.values())
        try:
            env.step(1)
            results[name + "_latches"] = False
        except RuntimeError:
            results[name + "_latches"] = True
    env.cfg["ir_outside_measured_range"] = "invalid"
    env.reset(7, (10, 10))
    _, _, terminal, _, info = env.step(0)
    results["strict_unmeasured_range"] = terminal and info["reason"] == "sensor" and info["applied_action"] == 0
    env.cfg["ir_outside_measured_range"] = "assumed"
    env.reset(7, (10, 10))  # Empty ground isolates the turn-time guard from obstacles.
    for _ in range(18):
        _, _, terminal, _, info = env.step(2)
        if terminal:
            break
    results["turn_limit"] = terminal and info["reason"] == "turn_limit"
    env.reset(7)
    env.cfg["episode_steps"] = 2
    env.step(0)
    _, _, terminal, truncated, info = env.step(0)
    results["time_limit"] = not terminal and truncated and info["applied_action"] == 0
    env.cfg["episode_steps"] = 200
    env.reset(7)
    try:
        env.step(4)
        results["invalid_action"] = False
    except ValueError:
        results["invalid_action"] = env.done and all(m.getAvailableTorque() == 0 for m in env.motors.values())
    env.reset(7)
    actions = []
    coverage = set()
    history = []
    for _ in range(120):
        _, _, terminal, truncated, info = env.step_baseline()
        actions.append(info["applied_action"])
        coverage.update(info["ir_response_coverage"])
        history.append(info)
        if terminal or truncated:
            break
    results["b7_reference_exercised"] = 1 in actions and (2 in actions or 3 in actions)
    return {"passed": all(results.values()), "checks": results,
            "baseline_end_reason": info["reason"], "baseline_steps": len(actions),
            "baseline_ir_coverage": sorted(coverage),
            "baseline_stop": info["stop_diagnostic"], "history": history,
            "preview_only": True, "trained_ai": False, "firmware_library": str(env.bridge.library_path)}


robot = Supervisor()
env = None
if len(sys.argv) == 3 and sys.argv[1] == "--smoke":
    try:
        env = RcCarEnvironment(robot)
        result = checks(env)
    except Exception as exc:
        result = {"passed": False, "error": repr(exc)}
    finally:
        if env is not None:
            env.close()
    Path(sys.argv[2]).write_text(json.dumps(result, indent=2), encoding="utf-8")
    robot.simulationQuit(0 if result["passed"] else 1)
else:
    try:
        env = RcCarEnvironment(robot)
        env.reset(7)
        keyboard = robot.getKeyboard()
        keyboard.enable(env.dt)
        active = False
        print("ENVIRONMENT PREVIEW, NOT AI: A=B7 reference start, S=stop, R=reset stopped. Click the 3D view.")
        while True:
            key = keyboard.getKey()
            while key != -1:
                if key == ord("R"):
                    active = False
                    env.reset(7)
                    print("Reset complete; stopped. A starts B7 reference.")
                elif key in (ord("S"), ord("0")):
                    active = False
                    env._drive(0)
                    env.applied, env.done, env.reason = 0, True, "manual_stop"
                    print("Stopped. R then A starts a new session.")
                elif key == ord("A") and not env.done:
                    active = True
                key = keyboard.getKey()
            if active:
                _, reward, terminal, truncated, info = env.step_baseline()
                print(f"B7 reference action={info['applied_action']} reward={reward:.3f} reason={info['reason']}")
                if terminal or truncated:
                    active = False
                    print("Episode ended; motors off. R resets stopped.")
            else:
                env._drive(0)
                if robot.step(env.dt) == -1:
                    break
                env._measure({})
    finally:
        if env is not None:
            env.close()
