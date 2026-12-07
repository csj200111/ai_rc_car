"""Host checks of the actual C sensor pipeline and policy guard, no target build."""
import math
from firmware_bridge import FirmwareBridge, observation


def run():
    b = FirmwareBridge()
    def sample(now, values=(700, 500, 500), status=(1, 1, 1)):
        for ch, value in enumerate(values):
            b.publish(ch, status[ch], value, now)
        return b.read(now)
    try:
        assert b.guard(1) != 0  # default invalid input
        rows = sample(0)
        assert all(row[5] == 5 and not row[2] for row in rows)  # median warm-up
        sample(100)
        rows = sample(200)
        assert all(row[2] and row[3] == 0 and row[4] == 3 for row in rows)
        for now in (201, 202, 203):  # repeated reads cannot invent new FAR confirmations
            assert all(row[3] == 0 for row in b.read(now))
        sample(300)
        rows = sample(400)
        assert all(row[3] == 2 for row in rows) and b.guard(1) == 0
        assert len(observation(rows, 1)) == 19
        assert all(math.isfinite(v) and 0 <= v <= 1 for v in observation(rows, 1))
        sample(500, (700, 4095, 500))
        assert b.guard(1) != 0  # raw ADC rail blocks even if median is still FAR
        for now in (600, 700, 800, 900, 1000):
            sample(now)
        sample(1100, (100, 500, 500))
        sample(1200, (100, 500, 500))
        assert b.guard(0) == 2 and b.guard(2) == 2  # front hard-near
        for now in (1300, 1400, 1500, 1600, 1700):
            sample(now)
        assert b.guard(1) == 0
        rows = b.read(2200)
        assert all(row[5] == 2 and not row[2] for row in rows)  # exactly 500 ms stale
        rows = b.read(2201, False)
        assert all(row[5] == 6 for row in rows)
        assert b.guard(1) != 0
        b.reset()
        sample(0, status=(1, 0, 1))
        assert b.guard(2) != 0
        # Exact reported E7 snapshot: received values are usable, but all sides
        # blocked at 27.5 cm must still yield obstacle stop, never sensor error.
        b.reset()
        for now in (0,100,200,300,400):
            rows=sample(now,(275,747,1778))
        assert all(row[2] and row[3]==1 and row[4]==0 for row in rows)
        assert all(b.guard(a)==2 for a in range(4))
        # With one free side, the same front band and right IR allow left escape.
        for now in (500,600,700,800,900):
            rows=sample(now,(275,500,1778))
        assert b.guard(0)==0 and b.guard(2)==0 and b.guard(1)==2 and b.guard(3)==2
        # Both IR near may continue straight only when the front is clear.
        b.reset()
        for now in (0,100,200,300,400):
            sample(now,(600,1778,1778))
        assert b.guard(1)==0 and b.guard(2)==2 and b.guard(3)==2
        sample(500,(600,4095,1778))
        assert b.guard(1)==1  # saturated raw input still rejects the median
        assert b.settle_ms == 150 and b.turn_limit_ms == 5000
        print(f"Sensor/observation contract checks passed: {b.library_path}")
    finally:
        b.close()


if __name__ == "__main__":
    run()
