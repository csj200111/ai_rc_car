"""Check measurement provenance, seeded raw noise and the actual C filter/guard."""
import json
import random
from statistics import median

from build_ir_profile import ROOT, build
from firmware_bridge import FirmwareBridge
from ir_response import IrResponse


def run():
    profile = json.loads((ROOT / "ir_profile.json").read_text(encoding="utf-8"))
    assert profile == build()  # includes original file hashes and target health checks
    response = IrResponse(profile)
    expected = {"IL": [815.5, 643.5, 508.5, 371], "IR": [942.5, 707.5, 513.5, 429]}
    for ch, points in profile["channels"].items():
        assert [p["raw_stats"]["median"] for p in points] == expected[ch]
        assert sum(p["count"] for p in points) == 80
        for p in points:
            draws = [response.sample(ch, p["distance_m"], random.Random(seed))[0] for seed in range(100)]
            assert set(draws) <= set(p["raw_sorted"]) and len(set(draws)) > 1
        a, b = random.Random(42), random.Random(42)
        assert [response.sample(ch, 0.35, a) for _ in range(20)] == [response.sample(ch, 0.35, b) for _ in range(20)]
        assert response.sample(ch, 0.35, a, noise=False) == (round(sum(expected[ch][1:3]) / 2), 1, "interpolated")
        for d in (0.15, 0.51, 2.0):
            assert response.sample(ch, d, a)[2] == "assumed_outside_range"
            assert response.sample(ch, d, a, outside="invalid") == (0, 0, "outside_measured_range")
        for d in (float("nan"), float("inf"), -1, 0, 0.09):
            assert response.sample(ch, d, a)[1] == 0
    b = FirmwareBridge()
    try:
        # Median anchor values reproduce the established N20/F30-50 classification.
        for distance in (0.2, 0.3, 0.4, 0.5):
            b.reset()
            for now in range(0, 672, 112):
                b.publish(0, 1, 700, now)
                for index, ch in enumerate(("IL", "IR"), 1):
                    raw, valid, _ = response.sample(ch, distance, random.Random(0), noise=False)
                    b.publish(index, valid, raw, now)
                rows = b.read(now)
            assert all(row[3] == (1 if distance == 0.2 else 2) for row in rows[1:])
            assert (b.guard(1) == 0) == (distance != 0.2)
        # Raw observations go through median exactly once. Do not resample CSV F.
        b.reset()
        rng = random.Random(8)
        raw_history = []
        for now in range(0, 2240, 112):
            raw, valid, _ = response.sample("IL", 0.3, rng)
            raw_history.append(raw)
            for ch, value in enumerate((700, raw, 500)):
                b.publish(ch, valid, value, now)
            rows = b.read(now)
            assert rows[1][0] == raw
            if len(raw_history) >= 3:
                assert rows[1][1] == median(raw_history[-3:])
        # Missing range evidence in strict mode must block even STOP eligibility.
        raw, valid, _ = response.sample("IL", 2.0, rng, outside="invalid")
        b.publish(1, valid, raw, 2240)
        b.read(2240)
        assert b.guard(1) != 0
        print("IR response checks passed: provenance, 160 target samples, seeded noise, anchor states, raw median, strict range guard.")
    finally:
        b.close()


if __name__ == "__main__":
    run()
