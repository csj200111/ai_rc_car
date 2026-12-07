"""Generate crossed rings; keep earlier evaluated worlds untouched."""
import json
from pathlib import Path
from staggered_geometry import layout
ROOT=Path(__file__).resolve().parent


def build():
    data={'description':'Crossed rings, balanced mirror cases and clear-start controls','revision':2,'goal_mode':'x_progress','goal_x_m':4.8,'episode_steps':600}
    for split,phases,rot,goals in [('train',(15,16,18),0,(.8,1,1.2,1.4,1.6,1.8)),('evaluation',(15.5,16.5),2,(1.05,1.35)),('heldout',(17,20),-2,(1.15,1.45))]:
        cases=[]
        for phase in phases:
            for mirror in (1,-1):
                cases.append({'kind':'staggered','boxes':layout(phase,rot*mirror,mirror),'goal_x_m':4.8,'phase':phase,'mirror':mirror})
        cases += [{'kind':'clear','boxes':[],'goal_x_m':g} for g in goals]
        data[split]=cases
    base=(ROOT/'worlds/rc_car_surround.wbt').read_text(encoding='utf-8')
    head=base[:base.index('DEF OBSTACLE_NODE Solid')].replace('position 0 -9 9','position 0 -11 11').replace('size 9.4 9.4 0.05','size 11 11 0.05')
    boxes=data['evaluation'][0]['boxes'];nodes=[]
    for i in range(36):
        x,y,a,w=boxes[i] if i<len(boxes) else [20+i,20,0,.45]
        name='OBSTACLE_NODE'+(f'_{i+1}' if i else '')
        color=('0.8 0.23 0.13','0.92 0.60 0.1','0.18 0.38 0.78')[0 if i<8 else 1 if i<20 else 2]
        nodes.append(f'''DEF {name} Solid {{
 translation {x} {y} 0.125
 rotation 0 0 1 {a}
 name "crossed obstacle {i+1}"
 children [ Shape {{ appearance PBRAppearance {{ baseColor {color} roughness 1 metalness 0 }}
 geometry DEF RING_BOX_{i+1} Box {{ size 0.14 {w} 0.25 }} }} ]
 boundingObject USE RING_BOX_{i+1}
}}
''')
    world=head+''.join(nodes)
    return {ROOT/'staggered_scenarios.json':json.dumps(data,indent=2)+'\n',ROOT/'worlds/rc_car_staggered.wbt':world+'DEF CAR RcCar {}\n',ROOT/'worlds/rc_car_staggered_replay.wbt':world+'DEF CAR RcCar { controller "rc_car_staggered_replay" }\n'}


if __name__=='__main__':
    for p,s in build().items():p.write_text(s,encoding='utf-8')
    print('Generated crossed-ring worlds and balanced/clear scenarios.')
