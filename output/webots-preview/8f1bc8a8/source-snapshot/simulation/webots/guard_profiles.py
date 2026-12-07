"""Explicit simulation experiments; strict remains the firmware-compatible default."""
PROFILES = {"strict": 0, "clearance_v1": 1, "proximity_v2": 2}


def configure(core, name):
    if name not in PROFILES:
        raise ValueError("Unknown guard profile")
    if hasattr(core, "bridge"):
        core.bridge.profile = PROFILES[name]
    elif name != "strict":
        raise ValueError("Clearance experiment needs the actual host C bridge")
    if hasattr(core, "cfg") and (name != "strict" or "guard_profile" in core.cfg):
        core.cfg["guard_profile"] = name
