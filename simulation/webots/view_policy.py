"""Open the evaluated PPO replay in Webots, or check its controls headlessly."""
import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import uuid

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    tasks = parser.add_mutually_exclusive_group()
    tasks.add_argument("--multi", action="store_true")
    tasks.add_argument("--surround", action="store_true")
    tasks.add_argument("--staggered", action="store_true")
    tasks.add_argument("--randomized", action="store_true")
    parser.add_argument("--webots", default="C:/Program Files/Webots/msys64/ucrt64/bin/webots.exe")
    args = parser.parse_args()
    if not Path(args.webots).is_file():
        parser.error("Webots executable not found; use --webots with its path")
    run_id = uuid.uuid4().hex[:8]
    folder = ROOT.parents[1] / "output/webots-replay" / run_id
    folder.mkdir(parents=True)
    controller = "rc_car_randomized_replay" if args.randomized else "rc_car_staggered_replay" if args.staggered else "rc_car_surround_replay" if args.surround else "rc_car_multi_replay" if args.multi else "rc_car_replay"
    world = ROOT / "worlds" / (controller + ".wbt")
    report = folder / "result.json"
    if args.check:
        template = world.read_text(encoding="utf-8")
        token = f'controller "{controller}"'
        if template.count(token) != 1:
            raise RuntimeError("Replay world must reference rc_car_replay once")
        world = ROOT / "worlds" / f"_replay_verify_{run_id}.wbt"
        world.write_text(template.replace(token, token + ' controllerArgs [ "--verify-report" ' +
                         json.dumps(report.as_posix()) + ' ]'), encoding="utf-8")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [args.webots, "--stdout", "--stderr", f"--port={port}"]
    command += ["--batch", "--minimize", "--no-rendering", "--mode=fast"] if args.check else ["--mode=realtime"]
    command.append(str(world))
    startup = None
    if os.name == "nt" and args.check:
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
    try:
        with (folder / "webots.log").open("w", encoding="utf-8") as log:
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                startupinfo=startup, env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"),
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0)
            (folder / "launch.json").write_text(json.dumps({"pid": process.pid, "world": str(world),
                "visible": not args.check, "command": command}, indent=2), encoding="utf-8")
            if not args.check:
                print("Webots replay launched. Click its 3D view and press A.")
                print(f"Log: {folder / 'webots.log'}")
                return
            try:
                code = process.wait(timeout=120)
            except subprocess.TimeoutExpired:
                if os.name == "nt":
                    subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                                   capture_output=True, startupinfo=startup, check=False)
                else:
                    process.kill()
                process.wait(timeout=10)
                raise SystemExit(f"Replay check timed out: {folder / 'webots.log'}")
        if not report.exists():
            raise SystemExit(f"No replay result (exit {code}): {folder / 'webots.log'}")
        result = json.loads(report.read_text(encoding="utf-8"))
        print(json.dumps(result, indent=2))
        print(f"Report: {report}")
        if code != 0 or not result["passed"]:
            raise SystemExit(1)
    finally:
        if args.check:
            world.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
