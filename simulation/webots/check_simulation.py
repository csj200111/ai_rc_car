"""Run a separate, bounded Webots instance; never connects to a real board."""
import argparse
import ast
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import uuid

from generate import ROOT, build
from scenario_sets import model_scenario


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--webots", default="C:/Program Files/Webots/msys64/ucrt64/bin/webots.exe")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--learning", action="store_true", help="Check reset/step and sensor/guard episodes")
    mode.add_argument("--training-check", action="store_true", help="Check Gym API, 1024-step PPO, save/load and development evaluation")
    mode.add_argument("--fit-motion", action="store_true", help="Fit effective action speeds; report only")
    mode.add_argument("--verify-motion", action="store_true", help="Verify the stored motion fit")
    mode.add_argument("--continue-training", action="store_true")
    mode.add_argument("--evaluate-model", type=Path)
    mode.add_argument("--multi-check", action="store_true")
    parser.add_argument("--scenario-set", choices=("single", "multi", "surround", "staggered", "randomized"))
    parser.add_argument("--development", action="store_true")
    parser.add_argument("--steps", type=int, default=32768)
    parser.add_argument("--resume", type=Path, default=ROOT.parents[1] / "output/webots-preview/6cdf795f/ppo-pipeline-smoke.zip")
    parser.add_argument("--action-interval-ms", type=int, choices=(112, 224))
    parser.add_argument("--entropy-coef", type=float)
    parser.add_argument("--reward-profile", choices=("world_x_progress_v1", "potential_v2", "navigation_v3", "clearance_v4"))
    parser.add_argument("--bootstrap", action="store_true")
    parser.add_argument("--guard-profile", choices=("strict", "clearance_v1", "proximity_v2"))
    args = parser.parse_args()
    if (args.action_interval_ms is not None or args.entropy_coef is not None or args.reward_profile is not None or args.bootstrap) and not args.continue_training:
        parser.error("Training overrides require --continue-training")
    if args.guard_profile is not None and not (args.continue_training or args.evaluate_model):
        parser.error("Guard overrides require training or frozen evaluation")
    if args.entropy_coef is not None and not 0 <= args.entropy_coef <= 0.1:
        parser.error("Entropy coefficient must be finite and between 0 and 0.1")
    if args.continue_training and (not args.resume.is_file() or args.steps < 128 or args.steps > 131072 or args.steps % 128):
        parser.error("Continuation needs an existing model and 128..131072 steps divisible by 128")
    if args.development and args.evaluate_model is None:
        parser.error("--development requires --evaluate-model")
    if args.evaluate_model is not None and not args.evaluate_model.is_file():
        parser.error("Evaluation requires an existing model")
    scenario = args.scenario_set or ("multi" if args.multi_check else
        model_scenario(args.evaluate_model or args.resume) if args.evaluate_model or args.continue_training else "single")
    if scenario != "single" and not (args.multi_check or args.continue_training or args.evaluate_model):
        parser.error("Multi task supports --multi-check, --continue-training or --evaluate-model")
    for path, expected in build().items():
        if path.read_text(encoding="utf-8") != expected:
            raise SystemExit("Run generate.py before checking the model")
    for source in ROOT.rglob("*.py"):
        ast.parse(source.read_text(encoding="utf-8"), filename=str(source))
    run_id = uuid.uuid4().hex[:8]
    out = ROOT.parents[1] / "output" / "webots-preview" / run_id
    out.mkdir(parents=True)
    report = out / "result.json"
    world = ROOT / "worlds" / f"_smoke_{run_id}.wbt"
    template = (ROOT / ("worlds/rc_car.wbt" if scenario == "single" else f"worlds/rc_car_{scenario}.wbt")).read_text(encoding="utf-8")
    controller = 'controller "rc_car_learning" ' if args.learning else ''
    command_mode = '--smoke'
    if args.training_check or args.continue_training or args.evaluate_model is not None or args.multi_check:
        controller = 'controller "rc_car_train" '
    if args.fit_motion or args.verify_motion:
        controller = 'controller "rc_car_fit" '
        command_mode = '--fit' if args.fit_motion else '--verify'
    controller_args = [command_mode, report.as_posix()]
    if args.continue_training:
        controller_args = ["--continue-training", report.as_posix(), "--resume", args.resume.resolve().as_posix(), "--steps", str(args.steps)]
        if args.action_interval_ms is not None:
            controller_args += ["--action-interval-ms", str(args.action_interval_ms)]
        if args.entropy_coef is not None:
            controller_args += ["--entropy-coef", str(args.entropy_coef)]
        if args.reward_profile is not None:
            controller_args += ["--reward-profile", args.reward_profile]
        if args.bootstrap:
            controller_args += ["--bootstrap"]
    if args.evaluate_model is not None:
        controller_args = ["--evaluate-only", report.as_posix(), "--resume", args.evaluate_model.resolve().as_posix()]
    if args.guard_profile is not None:
        controller_args += ["--guard-profile", args.guard_profile]
    if args.development:
        controller_args += ["--development"]
    if args.multi_check:
        controller_args = ["--environment-check", report.as_posix()]
    if args.continue_training or args.evaluate_model is not None or args.multi_check:
        controller_args += ["--scenario-set", scenario]
    world.write_text(template.replace('DEF CAR RcCar {}',
        'DEF CAR RcCar { ' + controller + 'controllerArgs [ ' + ' '.join(json.dumps(a) for a in controller_args) + ' ] }'), encoding="utf-8")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [args.webots, "--batch", "--minimize", "--mode=fast", "--no-rendering",
               "--stdout", "--stderr", f"--port={port}", str(world)]
    startup = None
    if os.name == "nt":
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    try:
        with (out / "webots.log").open("w", encoding="utf-8") as log:
            process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT,
                                       startupinfo=startup, env=env)
            try:
                code = process.wait(timeout=(3600 if scenario == "randomized" else 1800 if scenario == "surround" else 900) if args.continue_training else (900 if scenario == "randomized" else 300 if args.training_check or args.evaluate_model is not None else 90))
            except subprocess.TimeoutExpired:
                if os.name == "nt":
                    subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                                   capture_output=True, startupinfo=startup, check=False)
                else:
                    process.kill()
                process.wait(timeout=10)
                raise SystemExit(f"Webots timed out. Log: {out / 'webots.log'}")
        if not report.exists():
            raise SystemExit(f"No controller report (exit {code}). Log: {out / 'webots.log'}")
        result = json.loads(report.read_text(encoding="utf-8"))
        print(json.dumps({k: v for k, v in result.items() if k not in ("history", "learned_evaluation", "b7_evaluation", "source_sha256", "initial_evaluation", "bootstrap_evaluation", "heldout_evaluation")}, indent=2))
        print(f"Report: {report}")
        if code != 0 or not result["passed"]:
            raise SystemExit(1)
    finally:
        world.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
