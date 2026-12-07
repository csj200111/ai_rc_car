"""Simulation-only manual preview; no UART, PWM mapping or AI policy yet."""
import json
import math
import sys
from pathlib import Path

from controller import Supervisor

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from drive_model import wheel_targets
CONFIG = json.loads((ROOT / "vehicle.json").read_text(encoding="utf-8"))
PREVIEW = CONFIG["preview_only"]
robot = Supervisor()
step_ms = int(robot.getBasicTimeStep())
motors = {name: robot.getDevice(name) for name in ("FL", "FR", "RL", "RR")}
sensors = {s["name"]: robot.getDevice(s["name"]) for s in CONFIG["sensor_mounts"]}
for motor in motors.values():
    motor.setPosition(float("inf"))
    motor.setVelocity(0)
    motor.setAvailableTorque(0)
for sensor in sensors.values():
    sensor.enable(step_ms)


def drive(action):
    """Zero output means no motor torque (coast), not a velocity-zero brake."""
    targets = wheel_targets(CONFIG, action)
    for name, motor in motors.items():
        # Supervisor loadState also restores joint control state.
        motor.setPosition(float("inf"))
        active = targets[name] > 0
        motor.setAvailableTorque(PREVIEW["motor_max_torque_nm"] if active else 0)
        motor.setVelocity(targets[name])


def tick(seconds):
    for _ in range(math.ceil(seconds * 1000 / step_ms)):
        if robot.step(step_ms) == -1:
            raise RuntimeError("Simulation closed before check completed")


def pose():
    node = robot.getSelf()
    orientation = node.getOrientation()
    return {"xyz": node.getPosition(), "yaw": math.atan2(orientation[3], orientation[0])}


def smoke(output):
    result = {"simulator": "Webots", "preview_only": True, "checks": {}}
    node = robot.getSelf()
    try:
        tick(0.5)
        node.saveState("settled")
        initial = pose()
        tick(0.5)
        result["checks"]["initial_stop"] = math.dist(initial["xyz"], pose()["xyz"]) < 0.002
        readings = {name: sensor.getValue() for name, sensor in sensors.items()}
        result["sensors_m"] = readings
        result["checks"]["front_obstacle_distance"] = 0.50 < readings["US_proxy"] < 0.57
        result["checks"]["sensors_finite"] = all(math.isfinite(x) and 0 <= x <= 2 for x in readings.values())
        robot.getFromDef("OBSTACLE_NODE").getField("translation").setSFVec3f([10, 10, 0.125])
        for action in ("F", "L", "R"):
            drive("S")
            node.loadState("settled")
            node.resetPhysics()
            tick(0.25)
            start = pose()
            drive(action)
            tick(1.5)
            end = pose()
            delta_yaw = math.atan2(math.sin(end["yaw"] - start["yaw"]), math.cos(end["yaw"] - start["yaw"]))
            result[action] = {"start": start, "end": end, "delta_yaw": delta_yaw,
                              "motor_commands": {name: {"rad_s": m.getVelocity(), "torque_limit_nm": m.getAvailableTorque()}
                                                 for name, m in motors.items()}}
            if action == "F":
                ok = end["xyz"][0] - start["xyz"][0] > 0.05 and abs(delta_yaw) < 0.15
            else:
                ok = delta_yaw > 0.02 if action == "L" else delta_yaw < -0.02
            result["checks"][action] = ok and 0.02 < end["xyz"][2] < 0.06
            drive("S")
            result["checks"][f"{action}_stop_torque"] = all(m.getAvailableTorque() == 0 for m in motors.values())
            tick(0.75)
            result["checks"][f"{action}_settled_after_stop"] = math.sqrt(sum(v * v for v in node.getVelocity()[:3])) < 0.01
        result["passed"] = all(result["checks"].values())
    except Exception as exc:
        result["passed"] = False
        result["error"] = repr(exc)
    finally:
        drive("S")
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(result, indent=2), encoding="utf-8")
        print("RC_CAR_SMOKE " + json.dumps(result), flush=True)
        robot.simulationQuit(0 if result["passed"] else 1)


if len(sys.argv) == 3 and sys.argv[1] == "--smoke":
    smoke(Path(sys.argv[2]))
else:
    keyboard = robot.getKeyboard()
    keyboard.enable(step_ms)
    print("SIMULATION PREVIEW: click the 3D view. W=forward J=left E=right S/0=coast stop.")
    print("Commands latch. Effective action speeds from vehicle.json; sensors are distance proxies in metres, not ADC.")
    keys = {ord("W"): "F", ord("J"): "L", ord("E"): "R", ord("S"): "S", ord("0"): "S"}
    action = "S"
    next_report = 0
    while robot.step(step_ms) != -1:
        key = keyboard.getKey()
        while key != -1:
            if key in keys:
                action = keys[key]
                drive(action)
            key = keyboard.getKey()
        if robot.getTime() >= next_report:
            values = " ".join(f"{name}={sensor.getValue():.3f}m" for name, sensor in sensors.items())
            print(f"SIM {action} {values}")
            next_report = robot.getTime() + 1
