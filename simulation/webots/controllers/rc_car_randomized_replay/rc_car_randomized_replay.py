"""Visible playback of the frozen, evaluated PPO model; never trains."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from controller import Supervisor
from policy_replay import Replay
from multi_replay_checks import checks

parser = argparse.ArgumentParser()
parser.add_argument("--verify-report", type=Path)
args = parser.parse_args()
robot = Supervisor()
replay = None
try:
    keyboard = None
    if args.verify_report is None:
        keyboard = robot.getKeyboard()
        keyboard.enable(int(robot.getBasicTimeStep()))
    root = Path(__file__).resolve().parents[2]
    manifest = json.loads((root / "randomized_replay_model.json").read_text(encoding="utf-8"))
    replay = Replay(robot, keyboard, model_path=root.parents[1] / manifest["model"],
        model_sha256=manifest["sha256"], scenario_set="randomized", failed_index=manifest["failed_index"])
    replay.index = manifest.get("initial_case", 0)
    replay.reset()
    if args.verify_report:
        result = checks(replay, manifest)
    else:
        print("PPO replay ready. Click 3D view: A=start, S=stop, R=reset, N/P=case, T=set, F=blocked case.", flush=True)
        while True:
            keys = replay.core.pending.copy()
            replay.core.pending.clear()
            # A stop wins over any simultaneous start/selection input.
            if keys & {ord("S"), ord("0")}:
                replay.stop()
            else:
                for key in sorted(keys):
                    replay.key(key)
            replay.advance()
except Exception as exc:
    import traceback
    traceback.print_exc()
    result = {"passed": False, "error": repr(exc)}
finally:
    if replay is not None:
        replay.close()
if args.verify_report:
    args.verify_report.write_text(json.dumps(result, indent=2), encoding="utf-8")
    robot.simulationQuit(0 if result["passed"] else 1)
