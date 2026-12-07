"""Match endpoint distance/angle at the reported command windows, on empty ground."""
import json
import hashlib
import math
from pathlib import Path
import sys

from controller import Supervisor

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from drive_model import wheel_targets

robot = Supervisor()
dt = int(robot.getBasicTimeStep())
cfg = json.loads((ROOT / "vehicle.json").read_text(encoding="utf-8"))
measurements = json.loads((ROOT / "motion_measurements.json").read_text(encoding="utf-8"))
node = robot.getSelf()
motors = {name: robot.getDevice(name) for name in ("FL", "FR", "RL", "RR")}


def drive(action, speed=None):
    targets = wheel_targets(cfg, action)
    for name, motor in motors.items():
        active = targets[name] > 0
        motor.setPosition(float("inf"))
        motor.setAvailableTorque(cfg["preview_only"]["motor_max_torque_nm"] if active else 0)
        motor.setVelocity((speed if speed is not None else targets[name]) if active else 0)


def tick(seconds):
    for _ in range(math.ceil(seconds * 1000 / dt)):
        if robot.step(dt) == -1:
            raise RuntimeError("Simulation closed")


def yaw():
    m = node.getOrientation()
    return math.atan2(m[3], m[0])


def trial(action, speed=None):
    drive("S")
    node.loadState("fit_initial")
    node.resetPhysics()
    drive("S")
    tick(0.25)
    start = node.getPosition()
    last_yaw, total_yaw = yaw(), 0.0
    duration = measurements["trials"][action]["pc_write_interval_s"]
    drive(action, speed)
    for _ in range(math.ceil(duration * 1000 / dt)):
        tick(dt / 1000)
        current = yaw()
        total_yaw += math.atan2(math.sin(current - last_yaw), math.cos(current - last_yaw))
        last_yaw = current
    drive("S")
    # Include coast to a stable stop, not just the commanded interval endpoint.
    stopped = 0
    for i in range(math.ceil(2.0 * 1000 / dt)):
        tick(dt / 1000)
        current = yaw()
        total_yaw += math.atan2(math.sin(current - last_yaw), math.cos(current - last_yaw))
        last_yaw = current
        v = node.getVelocity()
        stopped = stopped + 1 if math.hypot(v[0], v[1]) < 0.005 and abs(v[5]) < 0.02 else 0
        if stopped >= 5:
            break
    if stopped < 5:
        raise RuntimeError("Trial failed to settle within two seconds")
    end = node.getPosition()
    return {"distance_m": math.dist(start[:2], end[:2]), "signed_angle_deg": math.degrees(total_yaw),
            "simulated_command_s": math.ceil(duration * 1000 / dt) * dt / 1000,
            "coast_and_settle_s": (i + 1) * dt / 1000, "end_xyz": end}


result = {"passed": False, "fit": {}, "trials": {}, "history": [], "record_sources": {}}
try:
    if len(sys.argv) != 3 or sys.argv[1] not in ("--fit", "--verify"):
        raise ValueError("Run via check_simulation.py --fit-motion or --verify-motion")
    for action, entry in measurements["trials"].items():
        record_path = ROOT.parents[1] / "output/motion-measurement" / entry["record"]
        if record_path.exists():
            record = json.loads(record_path.read_text(encoding="utf-8"))
            result["record_sources"][action] = str(record_path)
        else:
            record = measurements["record_snapshots"][action]
            result["record_sources"][action] = "Previously read excerpt in motion_measurements.json; original missing"
        if record["result"] != "timed_stop_confirmed" or record["command"] != f"DRIVE {action} 60":
            raise ValueError(f"Unusable measurement record: {record_path}")
        if abs((record["stop_write_ms"] - record["first_drive_write_ms"]) / 1000 - entry["pc_write_interval_s"]) > 1e-9:
            raise ValueError(f"Measurement timing mismatch: {record_path}")
    result["vehicle_sha256"] = hashlib.sha256((ROOT / "vehicle.json").read_bytes()).hexdigest()
    result["measurements_sha256"] = hashlib.sha256((ROOT / "motion_measurements.json").read_bytes()).hexdigest()
    robot.getFromDef("OBSTACLE_NODE").getField("translation").setSFVec3f([10, 10, 0.125])
    drive("S")
    tick(0.5)
    node.saveState("fit_initial")
    for action in ("F", "L", "R"):
        target = measurements["trials"][action]
        expected = target["distance_m"] if action == "F" else target.get("angle_deg_approx", target.get("fit_midpoint_deg"))
        metric = lambda r: r["distance_m"] if action == "F" else abs(r["signed_angle_deg"])
        if sys.argv[1] == "--fit":
            low, high = 0.5, 18.0
            best = None
            for _ in range(11):
                speed = (low + high) / 2
                outcome = trial(action, speed)
                error = abs(metric(outcome) - expected)
                result["history"].append({"action": action, "speed_rad_s": speed, **outcome})
                if best is None or error < best[0]:
                    best = (error, speed, outcome)
                if metric(outcome) < expected:
                    low = speed
                else:
                    high = speed
            _, speed, outcome = best
        else:
            speed = cfg["motion_fit"]["effective_wheel_rad_s"][action]
            outcome = trial(action)
        result["fit"][action] = speed
        tolerance = target["fit_tolerance_m"] if action == "F" else target["fit_tolerance_deg"]
        outcome["matches_target"] = abs(metric(outcome) - expected) <= tolerance
        outcome["direction_correct"] = abs(outcome["signed_angle_deg"]) < 3 if action == "F" else (
            outcome["signed_angle_deg"] > 0 if action == "L" else outcome["signed_angle_deg"] < 0)
        result["trials"][action] = outcome
    result["passed"] = all(r["matches_target"] and r["direction_correct"] for r in result["trials"].values())
except Exception as exc:
    result["error"] = repr(exc)
finally:
    drive("S")
    Path(sys.argv[-1]).write_text(json.dumps(result, indent=2), encoding="utf-8")
    robot.simulationQuit(0 if result["passed"] else 1)
