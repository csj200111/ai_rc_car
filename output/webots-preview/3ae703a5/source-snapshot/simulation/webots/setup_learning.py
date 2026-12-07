"""Install/check the project-local Windows Python 3.13 learning environment."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]
ENV = REPO / ".venv-learning"
PYTHON = ENV / "Scripts/python.exe"
LOCK = ROOT / "requirements-learning.lock.txt"


def verify():
    expected = dict(line.split("==") for line in LOCK.read_text().splitlines() if line and not line.startswith("#"))
    code = "import importlib.metadata as m,json,sys;print(json.dumps({k:m.version(k) for k in json.loads(sys.argv[1])}))"
    actual = json.loads(subprocess.check_output([str(PYTHON), "-B", "-c", code, json.dumps(expected)], text=True))
    if actual != expected:
        raise SystemExit(f"Learning dependency versions differ: {actual}")
    subprocess.run([str(PYTHON), "-m", "pip", "check"], check=True)
    print("Learning dependency lock verified.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="Check installed versions without network/install")
    args = parser.parse_args()
    if args.check:
        verify()
        return
    if sys.platform != "win32" or sys.version_info[:2] != (3, 13):
        raise SystemExit("This lock was validated with Windows CPython 3.13. Run C:/Python313/python.exe.")
    if not PYTHON.exists():
        subprocess.run([sys.executable, "-m", "venv", str(ENV)], check=True)
    subprocess.run([str(PYTHON), "-m", "pip", "install", "--disable-pip-version-check",
                    "--index-url", "https://download.pytorch.org/whl/cpu", "torch==2.15.0+cpu"], check=True)
    subprocess.run([str(PYTHON), "-m", "pip", "install", "--disable-pip-version-check",
                    "--index-url", "https://pypi.org/simple", "-r", str(LOCK)], check=True)
    verify()
    runtime = ROOT / "controllers/rc_car_train/runtime.ini"
    runtime.write_text(f"[python]\nCOMMAND = {PYTHON.as_posix()}\nOPTIONS = -B\n", encoding="utf-8", newline="\n")
    print(f"Controller configured: {runtime}")


if __name__ == "__main__":
    main()
