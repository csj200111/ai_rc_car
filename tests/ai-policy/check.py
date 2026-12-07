"""Host C/PyTorch numerical parity and PC timing; never a TC275 timing claim."""
import argparse
import ctypes as ct
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time
import numpy as np
import torch
from stable_baselines3 import PPO

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'simulation/webots'))
from firmware_bridge import observation


def run(model_path, samples):
    torch.set_num_threads(1)
    out=ROOT/'output/ai-integration-2026-12-07';out.mkdir(parents=True,exist_ok=True)
    library=out/'ai-policy.dll'
    args=['C:/msys64/ucrt64/bin/gcc.exe','-std=c99','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',
          '-shared','-static-libgcc','-ffp-contract=off','-I',str(ROOT/'tc275'),
          str(ROOT/'tests/ai-policy/bridge.c'),'-lm','-o',str(library)]
    build=subprocess.run(args,capture_output=True,text=True)
    (out/'host-build.log').write_text(build.stdout+build.stderr);build.check_returncode()
    lib=ct.CDLL(str(library));fp=ct.POINTER(ct.c_float);up=ct.POINTER(ct.c_uint)
    lib.predict.argtypes=[fp,fp,up];lib.predict.restype=ct.c_int
    lib.encode.argtypes=[up,up,up,ct.c_uint,fp]
    lib.batch.argtypes=[fp,ct.c_uint,ct.c_uint];lib.batch.restype=ct.c_uint
    rng=np.random.default_rng(20261207)
    vectors=[]
    # Real channel encoding, thresholds, UNKNOWN/NEAR/FAR and all previous actions.
    for n in range(4000):
        values=[int(v) for v in rng.integers(0,5000,3)]
        valid=[int(v) for v in rng.integers(0,2,3)]
        states=[int(v) for v in rng.integers(0,3,3)]
        previous=n%4
        c=(ct.c_float*19)()
        lib.encode((ct.c_uint*3)(*values),(ct.c_uint*3)(*valid),(ct.c_uint*3)(*states),previous,c)
        py=np.asarray(observation([[0,values[i],valid[i],states[i]] for i in range(3)],previous),dtype=np.float32)
        assert np.array_equal(py,np.asarray(c)),(values,list(c),py)
        vectors.append(py)
    vectors.extend(rng.random((2000,19),dtype=np.float32))
    for path in samples:
        vectors.extend(np.load(path)['observations'])
    x=np.ascontiguousarray(vectors,dtype=np.float32)
    model=PPO.load(model_path,device='cpu')
    sha=hashlib.sha256(Path(model_path).read_bytes()).hexdigest()
    assert sha in (ROOT/'tc275/AiPolicyWeights.h').read_text()
    with torch.no_grad():
        features=model.policy.extract_features(torch.from_numpy(x))
        logits=model.policy.action_net(model.policy.mlp_extractor.forward_actor(features)).numpy()
    actions=model.predict(x,deterministic=True)[0]
    actual=np.zeros_like(logits);predicted=[]
    for i,row in enumerate(x):
        action=ct.c_uint(99)
        assert lib.predict(row.ctypes.data_as(fp),actual[i].ctypes.data_as(fp),ct.byref(action))
        predicted.append(action.value)
    errors=np.abs(actual-logits)
    mismatches=np.flatnonzero(np.asarray(predicted)!=actions)
    assert not len(mismatches),mismatches[:10]
    assert errors.max()<1e-4,float(errors.max())
    for bad in (float('nan'),float('inf'),float('-inf'),-0.01,1.01):
        row=x[0].copy();row[0]=bad;action=ct.c_uint(99);buf=(ct.c_float*4)()
        assert not lib.predict(row.ctypes.data_as(fp),buf,ct.byref(action)) and action.value==0
    timing=[];subset=x[:1000]
    for _ in range(12):
        start=time.perf_counter_ns();lib.batch(subset.ctypes.data_as(fp),len(subset),10)
        timing.append((time.perf_counter_ns()-start)/10000/1000)
    result=dict(passed=True,model_sha256=sha,vectors=len(x),encoding_cases=4000,
                action_mismatches=len(mismatches),max_abs_logit_error=float(errors.max()),
                invalid_inputs_stop=True,weight_bytes=lib.weight_bytes(),workspace_bytes=lib.workspace_bytes(),
                host_mean_us=float(np.mean(timing)),host_batch_mean_p95_us=float(np.percentile(timing,95)),
                target_build=False,target_time_us=None,target_stack_bytes=None,
                note='PC native C timing; TC275 cycles, linked flash/RAM and stack require user ADS build and board measurement.')
    (out/'parity.json').write_text(json.dumps(result,indent=2))
    print(json.dumps(result,indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('model',type=Path);parser.add_argument('--samples',type=Path,nargs='*',default=[])
    args=parser.parse_args();run(args.model,args.samples)
