"""Reproduce the IR profile from the eight post-capacitor-change captures.

Reads original CSVs only. Filtered snapshots are reported, never used as raw input.
"""
import argparse
import csv
from datetime import datetime
import hashlib
import json
from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]
SOURCES = {
    "IL": [
        "20261129-175340-672-IL-20cm-3db9c318.csv",
        "20261129-175425-894-IL-30cm-47c1280b.csv",
        "20261129-175444-127-IL-40cm-bf3fa485.csv",
        "20261129-175515-517-IL-50cm-b7abcf4f.csv",
    ],
    "IR": [
        "IR/20261129-174909-377-IR-20cm-26674d73.csv",
        "IR/20261129-175006-621-IR-30cm-c6649e7b.csv",
        "IR/20261129-175026-645-IR-40cm-704687e4.csv",
        "IR/20261129-174742-481-IR-50cm-30d9b1f6.csv",
    ],
}


def stats(values):
    return {"min": min(values), "median": median(values), "max": max(values)}


def read_capture(path, channel, cm):
    with path.open(encoding="utf-8-sig", newline="") as handle:
        rows = list(csv.DictReader(handle))
    raw, filtered, sequences, times = [], [], [], []
    for row in rows:
        if row["target_channel"] != channel or float(row["reference_cm"]) != cm:
            raise ValueError(f"Wrong distance/target: {path}")
        if row["accepted"].lower() != "true" or row["rejection"]:
            raise ValueError(f"Rejected sample in selected capture: {path}")
        if tuple(int(row[channel + "_" + k]) for k in ("S", "V", "E")) != (1, 1, 0):
            raise ValueError(f"Unhealthy target: {path}")
        r, f, q = (int(row[channel + "_" + k]) for k in ("R", "F", "Q"))
        if not (0 < r < 4095 and 0 < f < 4095 and 0 <= q <= 65535):
            raise ValueError(f"Rail/range sample: {path}")
        timestamp = datetime.fromisoformat(row["captured_at"])
        if timestamp.utcoffset() is None:
            raise ValueError(f"Timestamp has no offset: {path}")
        if sequences and not (0 < (q - sequences[-1]) % 65536 < 32768):
            raise ValueError(f"Duplicate/backward sequence: {path}")
        if times and timestamp <= times[-1]:
            raise ValueError(f"Unordered timestamps: {path}")
        raw.append(r)
        filtered.append(f)
        sequences.append(q)
        times.append(timestamp)
    if len(rows) != 20:
        raise ValueError(f"Expected 20 accepted samples: {path}")
    return {
        "distance_m": cm / 100,
        "source": path.relative_to(REPO).as_posix(),
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "count": len(rows),
        "captured_first": rows[0]["captured_at"],
        "captured_last": rows[-1]["captured_at"],
        "snapshot_interval_s_median": median([(b - a).total_seconds() for a, b in zip(times, times[1:])]),
        "sequence_step_median": median([(b - a) % 65536 for a, b in zip(sequences, sequences[1:])]),
        "raw_sorted": sorted(raw),
        "raw_stats": stats(raw),
        "filtered_stats": stats(filtered),
    }


def build():
    channels = {ch: [read_capture(REPO / "output/ir-calibration" / name, ch, cm)
                     for name, cm in zip(names, (20, 30, 40, 50))]
                for ch, names in SOURCES.items()}
    return {
        "schema": 1,
        "calibrated_for_training": False,
        "provenance": "2026-11-29 post-100uF selection; conversation context and file times reviewed 2026-12-05. See IR_RESPONSE.md.",
        "measured_range_m": [0.2, 0.5],
        "method": "Raw empirical order-statistic resampling; equal-rank interpolation between distances. F only for audit. Independent draws do not reproduce temporal noise.",
        "channels": channels,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    path = ROOT / "ir_profile.json"
    expected = json.dumps(build(), ensure_ascii=False, indent=2) + "\n"
    if args.check:
        if path.read_text(encoding="utf-8") != expected:
            raise SystemExit("IR profile differs from source captures; run build_ir_profile.py")
        print("IR profile verified: 8 captures / 160 healthy target samples; source hashes match.")
    else:
        path.write_text(expected, encoding="utf-8", newline="\n")
        print(path)


if __name__ == "__main__":
    main()
