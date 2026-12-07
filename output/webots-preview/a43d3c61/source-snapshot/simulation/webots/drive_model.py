"""Effective action response fit; rad/s targets are NOT measured motor shaft speeds."""
def wheel_targets(vehicle, action):
    if isinstance(action, int):
        action = ("S", "F", "L", "R")[action]
    if action not in ("S", "F", "L", "R"):
        raise ValueError("Unknown action")
    fit = vehicle.get("motion_fit", {}).get("effective_wheel_rad_s", {})
    speed = fit.get(action, vehicle["preview_only"]["wheel_speed_rad_s"])
    return {name: speed if action == "F" or (action == "L" and name in ("FR", "RR")) or
            (action == "R" and name in ("FL", "RL")) else 0.0
            for name in ("FL", "FR", "RL", "RR")}
