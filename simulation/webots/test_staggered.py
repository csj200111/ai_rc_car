"""Crossed-route, startup, emergency versus fault, and removed timer checks."""
import json
import math
from pathlib import Path
from staggered_geometry import ray_gaps,path_to_exit,clearance,overlaps
from guard_profiles import configure
from firmware_bridge import FirmwareBridge

ROOT=Path(__file__).resolve().parent


def unit_checks():
    data=json.loads((ROOT/'staggered_scenarios.json').read_text())
    paths=[]
    for split in ('train','evaluation','heldout'):
        for case in data[split]:
            if case['kind']=='clear':continue
            boxes=case['boxes'];assert len(boxes)<=36 and not ray_gaps(boxes)
            path=path_to_exit(boxes)
            turns=[1 if b[1]>a[1] else -1 for a,b in zip(path,path[1:]) if abs(b[1]-a[1])>.01]
            assert sum(a!=b for a,b in zip(turns,turns[1:]))>=2
            margin=min(clearance(boxes,a[0]+(b[0]-a[0])*t/10,a[1]+(b[1]-a[1])*t/10)
                       for a,b in zip(path,path[1:]) for t in range(11))
            assert margin>math.hypot(.275,.16)/2+.07
            paths.append({'split':split,'phase':case['phase'],'mirror':case['mirror'],'minimum_centre_clearance_m':margin,'path':path})
    output=ROOT.parents[1]/'output/staggered-validation';output.mkdir(parents=True,exist_ok=True)
    (output/'geometry.json').write_text(json.dumps({'passed':True,'paths':paths},indent=2))
    # Profile-specific IR interpretation: closer high ADC is proximity, rails
    # and failed publications are still faults. Values are simulation assumptions.
    bridge=FirmwareBridge()
    try:
        bridge.profile=2
        for values,expected in [([350,800,900],0),([201,1007,1120],0),([200,600,600],2),([700,1008,600],2),([700,600,1121],2),([700,0,600],1),([700,4095,600],1)]:
            bridge.reset()
            for i in range(12):
                for ch,value in enumerate([700,600,600] if i<6 else values):bridge.publish(ch,1,value,i*112)
                bridge.read(i*112)
            assert all(bridge.guard(a)==expected for a in range(4)),(values,expected,[bridge.guard(a) for a in range(4)])
    finally:bridge.close()
    print('Crossed layout ray coverage, swept clearance paths, proximity thresholds and fault rails passed.')


def integration_checks(core):
    data=json.loads((ROOT/'staggered_scenarios.json').read_text());configure(core,'proximity_v2')
    checks={};clear=next(c for c in data['train'] if c['kind']=='clear')
    core.reset(7,clear);core.turn_at=core._now()-2000
    _,_,terminal,_,info=core.step(2)
    checks['rotation_time_alone_does_not_stop']=not terminal
    core.reset(7,clear)
    _,_,terminal,_,info=core.step(1,{'link':False})
    checks['link_loss_is_fault']=terminal and info['reason']=='sensor'
    core.reset(7,clear)
    for _ in range(5):
        _,_,terminal,_,info=core.step(1,{'raw_values':[150,600,600]})
        if terminal:break
    checks['near_sensor_is_emergency']=terminal and info['reason']=='near_obstacle'
    for case in data['evaluation'][:4]:
        _,info=core.reset(7,case)
        checks[f"oriented_nodes_{case['phase']}_{case['mirror']}"]=all(abs(n.getOrientation()[0]-math.cos(b[2]))<1e-6 and abs(n.getOrientation()[3]-math.sin(b[2]))<1e-6 for n,b in zip(core.obstacles,core.boxes))
    core.reset(7,clear)
    checks['empty_control_has_no_obstacles']=not core.boxes and not core._collision()
    return {'passed':all(checks.values()),'checks':checks}


if __name__=='__main__':unit_checks()
