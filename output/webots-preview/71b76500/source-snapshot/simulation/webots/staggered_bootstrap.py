"""Offline clearance-path demonstrations; policy sees only its 19 real inputs."""
import json
import math
import numpy as np
import torch
from staggered_geometry import path_to_exit


def warm_start(model,env,folder):
    if env.split!='train':raise ValueError('Training layouts only')
    rows=[];records=[]
    for case_id,case in enumerate(env.scenarios['train']):
        mirror=case.get('mirror',1)
        canonical=[[x,mirror*y,mirror*a,w] for x,y,a,w in case['boxes']]
        path=path_to_exit(canonical) if canonical else []
        path=[[x,mirror*y] for x,y in path]
        for repeat in range(3):
            obs,_=env.reset(seed=80000+case_id*10+repeat,options={'case_id':case_id})
            episode=[]
            for step in range(env.episode_steps):
                if not path:action=1
                else:
                    p=env.core.car.getPosition();m=env.core.car.getOrientation()
                    yaw=math.atan2(m[3],m[0])
                    nearest=min(range(len(path)),key=lambda i:math.hypot(p[0]-path[i][0],p[1]-path[i][1]))
                    target=path[min(len(path)-1,nearest+4)]
                    angle=math.atan2(target[1]-p[1],target[0]-p[0])
                    error=math.atan2(math.sin(angle-yaw),math.cos(angle-yaw))
                    action=1 if abs(error)<math.radians(11) else 2 if error>0 else 3
                episode.append((obs.copy(),action,4.0 if case['kind']=='clear' else 1.0))
                obs,_,terminal,truncated,info=env.step(action)
                if terminal or truncated:break
            # Safe prefixes teach approaching/steering; never imitate the action
            # that caused an emergency. Record partial versus complete explicitly.
            rows.extend(episode if info['is_success'] else episode[:-1])
            records.append({'case_id':case_id,'kind':case['kind'],'seed':80000+case_id*10+repeat,'reason':info['reason'],'steps':len(episode),'complete':info['is_success']})
        (folder/'bootstrap-progress.json').write_text(json.dumps({'completed_cases':case_id+1,'total_cases':len(env.scenarios['train']),'samples':len(rows)}))
    obs=torch.as_tensor(np.asarray([r[0] for r in rows]),device=model.device)
    actions=torch.as_tensor([r[1] for r in rows],device=model.device)
    weights=torch.as_tensor([r[2] for r in rows],device=model.device)
    counts=torch.bincount(actions,minlength=4).float()
    weights=weights/counts.clamp(min=1)[actions];weights/=weights.mean()
    actor=list(model.policy.mlp_extractor.policy_net.parameters())+list(model.policy.action_net.parameters())
    critic=list(model.policy.mlp_extractor.value_net.parameters())+list(model.policy.value_net.parameters())
    before=[p.detach().clone() for p in critic]
    optimizer=torch.optim.Adam(actor,lr=.002)
    for _ in range(700):
        dist=model.policy.get_distribution(obs)
        loss=-(dist.log_prob(actions)*weights).mean()
        optimizer.zero_grad();loss.backward();torch.nn.utils.clip_grad_norm_(actor,1);optimizer.step()
    assert all(torch.equal(a,b) for a,b in zip(before,critic))
    model.policy.optimizer.state.clear()
    np.savez_compressed(folder/'bootstrap-data.npz',observations=obs.cpu().numpy(),actions=actions.cpu().numpy())
    result={'method':'train_only_clearance_path_and_clear_controls','samples':len(rows),'action_counts':counts.tolist(),'complete_demos':sum(r['complete'] for r in records),'total_demos':len(records),'records':records,'critic_unchanged':True,'note':'World geometry labels offline demonstrations only; no planner at policy evaluation or replay. Failed traces contribute only safe prefixes.'}
    (folder/'bootstrap-summary.json').write_text(json.dumps(result,indent=2))
    return result
