"""Resolve saved task contracts without importing Torch in the launcher."""
import json
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parent


def model_scenario(path):
    with zipfile.ZipFile(path) as archive:
        contract = json.loads(archive.read("data")).get("rc_car_contract", {})
    name = contract.get("scenario_set", "single")
    if name not in ("single", "multi", "surround", "staggered", "randomized"):
        raise ValueError("Unknown model scenario set")
    return name


def scenario_path(name):
    if name not in ("single", "multi", "surround", "staggered", "randomized"):
        raise ValueError("Unknown scenario set")
    return ROOT / ("training_scenarios.json" if name == "single" else f"{name}_scenarios.json")
