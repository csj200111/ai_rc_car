"""Partial empirical ADC response; extrapolation remains explicitly assumed."""
import json
import math
from pathlib import Path


def interpolate(distance, curve):
    if distance <= curve[0][0]:
        return curve[0][1]
    for (x0, y0), (x1, y1) in zip(curve, curve[1:]):
        if distance <= x1:
            return y0 + (y1 - y0) * (distance - x0) / (x1 - x0)
    return curve[-1][1]


class IrResponse:
    def __init__(self, profile=None):
        self.profile = profile or json.loads(Path(__file__).with_name("ir_profile.json").read_text(encoding="utf-8"))
        if self.profile["schema"] != 1 or self.profile["calibrated_for_training"]:
            raise ValueError("Only the reviewed preview profile is supported")

    def sample(self, channel, distance, rng, *, noise=True, outside="assumed"):
        """Return (raw ADC, sample status, provenance), before firmware median.

        At anchors, noise draws one observed raw value; between anchors, use
        the same random rank at both ends. Independent draws are a preview
        assumption, not a measured time-series model. No firmware-range clamp.
        """
        if outside not in ("assumed", "invalid"):
            raise ValueError("outside must be assumed or invalid")
        points = self.profile["channels"][channel]
        if not math.isfinite(distance) or distance < 0.10:
            return 0, 0, "invalid_distance"
        low, high = self.profile["measured_range_m"]
        if low <= distance <= high:
            count = len(points[0]["raw_sorted"])
            rank = rng.randrange(count) if noise else None
            curve = [(p["distance_m"], p["raw_sorted"][rank] if noise else p["raw_stats"]["median"])
                     for p in points]
            coverage = "measured_anchor" if distance in [p["distance_m"] for p in points] else "interpolated"
        else:
            if outside == "invalid":
                return 0, 0, "outside_measured_range"
            # Legacy preview endpoints only; continuous joins to measured medians.
            # No-object/2 m readings are assumed FAR, not proven sensor health.
            curve = [(0.10, 1200 if channel == "IL" else 1300)]
            curve += [(p["distance_m"], p["raw_stats"]["median"]) for p in points]
            curve += [(0.80, 300), (2.0, 250)]
            coverage = "assumed_outside_range"
        return round(interpolate(distance, curve)), 1, coverage
