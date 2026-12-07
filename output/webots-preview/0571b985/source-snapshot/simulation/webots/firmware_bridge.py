"""Build/load a content-addressed host library of the current sensor/guard code."""
import ctypes as ct
import hashlib
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]
HEADERS = ("SensorCanProtocol.h", "ObstacleMonitor.h", "AvoidancePolicy.h", "DriveControl.h")


def build_library():
    # Median/packet code must be identical on both boards before using one copy.
    if (REPO / "tc275/SensorCanProtocol.h").read_bytes() != (REPO / "stm32/Core/Inc/SensorCanProtocol.h").read_bytes():
        raise RuntimeError("TC275/STM32 sensor protocol differs; review before simulation")
    source = ROOT / "firmware_bridge.c"
    digest = hashlib.sha256(source.read_bytes() + b"".join((REPO / "tc275" / h).read_bytes() for h in HEADERS)).hexdigest()[:16]
    output = REPO / "output/webots-host" / digest
    output.mkdir(parents=True, exist_ok=True)
    library = output / ("firmware.dll" if os.name == "nt" else "firmware.so")
    if not library.exists():
        compiler = os.environ.get("HOST_CC", "C:/msys64/ucrt64/bin/gcc.exe" if os.name == "nt" else "gcc")
        cmd = [compiler, "-shared", "-static-libgcc", "-std=c99", "-Wall", "-Wextra", "-Werror",
               "-Wno-unused-function", "-I", str(REPO / "tc275"), str(source), "-o", str(library)]
        if os.name != "nt":
            cmd.insert(1, "-fPIC")
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
        (output / "build.log").write_text(result.stdout + result.stderr, encoding="utf-8")
        result.check_returncode()
    return library


class FirmwareBridge:
    def __init__(self):
        self.library_path = build_library()
        self.lib = ct.CDLL(str(self.library_path))
        signatures = {
            "SB_Create": ([], ct.c_void_p), "SB_Destroy": ([ct.c_void_p], None),
            "SB_Reset": ([ct.c_void_p], None),
            "SB_Publish": ([ct.c_void_p] + [ct.c_uint] * 4, None),
            "SB_Read": ([ct.c_void_p, ct.c_uint, ct.c_uint, ct.POINTER(ct.c_uint)], None),
            "SB_Guard": ([ct.c_void_p, ct.c_uint], ct.c_uint),
            "SB_ReadProfile": ([ct.c_void_p, ct.c_uint, ct.c_uint, ct.POINTER(ct.c_uint), ct.c_uint], None),
            "SB_Select": ([ct.c_void_p, ct.c_uint], ct.c_uint),
            "SB_GuardProfile": ([ct.c_void_p, ct.c_uint, ct.c_uint], ct.c_uint),
            "SB_SettleMs": ([], ct.c_uint), "SB_TurnLimitMs": ([], ct.c_uint),
        }
        for name, (args, result) in signatures.items():
            fn = getattr(self.lib, name)
            fn.argtypes, fn.restype = args, result
        self.profile = 0
        self.handle = self.lib.SB_Create()
        if not self.handle:
            raise MemoryError("Bridge allocation failed")
        self.settle_ms = self.lib.SB_SettleMs()
        self.turn_limit_ms = self.lib.SB_TurnLimitMs()

    def close(self):
        if self.handle:
            self.lib.SB_Destroy(self.handle)
            self.handle = None

    def reset(self):
        self.lib.SB_Reset(self.handle)

    def publish(self, channel, status, raw, now):
        self.lib.SB_Publish(self.handle, channel, status, raw, now)

    def read(self, now, link=True):
        out = (ct.c_uint * 21)()
        self.lib.SB_ReadProfile(self.handle, now, link, out, self.profile)
        return [list(out[i * 7:(i + 1) * 7]) for i in range(3)]

    def guard(self, action):
        return self.lib.SB_GuardProfile(self.handle, action, self.profile)

    def select(self, previous):
        return self.lib.SB_Select(self.handle, previous)


def observation(channels, applied_action):
    """19 float inputs, all available on the car; no world pose or ideal distance."""
    values = [min(1.0, row[1] / scale) for row, scale in zip(channels, (4000, 4095, 4095))]
    valid = [float(row[2]) for row in channels]
    states = [float(row[3] == state) for row in channels for state in (0, 1, 2)]
    previous = [float(applied_action == action) for action in range(4)]
    return values + valid + states + previous
