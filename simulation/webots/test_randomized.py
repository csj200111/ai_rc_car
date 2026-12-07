"""Randomized split/geometry and real Webots reset/noise contracts."""
import json
import math
from pathlib import Path
from staggered_geometry import ray_gaps, path_to_exit, clearance
from guard_profiles import configure

ROOT=Path(__file__).resolve().parent


def unit_checks():
    data=json.loads((ROOT/'randomized_scenarios.json').read_text())
    splits=[{json.dumps(c,sort_keys=True) for c in data[s]} for s in ('train','evaluation','heldout')]
    assert not any(splits[i]&splits[j] for i in range(3) for j in range(i))
    for split in ('train','evaluation','heldout'):
        yaws=[]
        for c in data[split]:
            yaws.append(c['initial_yaw'])
            assert len(c['sensor_bias'])==3 and 0<c['us_noise_std_mm']<=10
            if not c['boxes']:continue
            assert len(c['boxes'])<=36 and not ray_gaps(c['boxes'])
            p=path_to_exit(c['boxes'],padding=.29)
            margin=min(clearance(c['boxes'],a[0]+(b[0]-a[0])*t/4,a[1]+(b[1]-a[1])*t/4)
                       for a,b in zip(p,p[1:]) for t in range(5))
            assert margin>=.27
        assert min(yaws)<0<max(yaws)
    print('PASS randomized: disjoint splits, mixed headings, noise, blocked straight rays and >=27cm centre-clearance paths')


def integration_checks(core):
    data=json.loads((ROOT/'randomized_scenarios.json').read_text());configure(core,'proximity_v2')
    c=data['evaluation'][0];traces=[]
    for _ in range(2):
        obs,_=core.reset(77,c);trace=[obs]
        m=core.car.getOrientation();assert abs(math.atan2(m[3],m[0])-c['initial_yaw'])<1e-4
        for _ in range(4):trace.append(core.step(1)[0])
        traces.append(trace)
    checks={'seeded_reset_exact':traces[0]==traces[1], 'initial_heading_applied':True}
    # Old scenarios reset added settings and keep their previous random stream.
    old=json.loads((ROOT/'staggered_scenarios.json').read_text())['evaluation'][0]
    core.reset(77,old)
    checks['legacy_noise_reset']=core.initial_yaw==0 and core.sensor_bias==[0,0,0] and core.cfg['us_noise_std_mm']==0 and core.ir_extra_std_adc==0
    clear=next(c for c in data['evaluation'] if not c['boxes'])
    core.reset(77,clear)
    _,_,terminal,_,info=core.step(1,{'link':False})
    checks['fault_still_stops']=terminal and info['reason']=='sensor'
    return dict(passed=all(checks.values()),checks=checks)


if __name__=='__main__':unit_checks()
