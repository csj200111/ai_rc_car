"""Crossed three-layer maze and explicit clear-start controls."""
import math
from learning_environment import RcCarEnvironment
from surround_environment import SurroundEnvironment
from staggered_geometry import overlaps


class StaggeredEnvironment(SurroundEnvironment):
    def __init__(self,robot):
        super().__init__(robot)
        self.box_fields=[robot.getFromDef(f"RING_BOX_{i}").getField("size") for i in range(1,37)]

    def reset(self,seed=0,obstacle_xy=None):
        case=obstacle_xy
        if not isinstance(case,dict) or case.get('kind') not in ('clear','staggered'):
            raise ValueError('Expected a staggered scenario record')
        boxes=case['boxes']
        if len(boxes)>36 or any(len(b)!=4 or not all(math.isfinite(v) for v in b) or b[3]<=0 for b in boxes):
            raise ValueError('Invalid oriented boxes')
        self.initial_yaw=float(case.get("initial_yaw", 0))
        self.sensor_bias=case.get("sensor_bias", [0, 0, 0])
        self.ir_extra_std_adc=case.get("ir_extra_std_adc", 0)
        self.cfg["us_noise_std_mm"]=case.get("us_noise_std_mm", 0)
        if not math.isfinite(self.initial_yaw) or len(self.sensor_bias)!=3 or not all(math.isfinite(v) for v in self.sensor_bias):
            raise ValueError("Invalid randomized sensor/pose settings")
        self.boxes=[list(b) for b in boxes]
        self.kind=case['kind'];self.goal_distance_m=case['goal_x_m']
        self.obstacle_positions=[b[:2] for b in boxes]
        self._drive(0)
        for i,node in enumerate(self.obstacles):
            x,y,a,w=boxes[i] if i<len(boxes) else [20+i,20,0,.45]
            node.getField('translation').setSFVec3f([x,y,.125])
            node.getField('rotation').setSFRotation([0,0,1,a])
            self.box_fields[i].setSFVec3f([.14,w,.25])
        return RcCarEnvironment.reset(self,seed,boxes[0][:2] if boxes else [20,20])

    def _info(self):
        info=RcCarEnvironment._info(self)
        info.update(obstacles_xy=self.obstacle_positions,layers=3 if self.boxes else 0,kind=self.kind)
        return info

    def _collision(self):
        p,m=self.car.getPosition(),self.car.getOrientation();yaw=math.atan2(m[3],m[0])
        return any(overlaps(p,yaw,.275,.16,b) for b in self.boxes if math.hypot(p[0]-b[0],p[1]-b[1]) < .17+math.hypot(.07,b[3]/2))

    def _outside_boundary(self):
        return max(abs(v) for v in self.car.getPosition()[:2])>5.2
