from controller import Supervisor
from pathlib import Path
robot = Supervisor()
for _ in range(32):
    if robot.step(16) == -1: break
robot.exportImage(str(Path(__file__).resolve().parents[2] / "view.png"), 100)
for _ in range(4):
    if robot.step(16) == -1: break
robot.simulationQuit(0)
