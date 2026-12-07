"""Simulation guard experiment boundaries; MCU headers remain unchanged."""
from firmware_bridge import FirmwareBridge
from learning_environment import RcCarEnvironment


def prime(bridge, values, valid=True):
    bridge.reset()
    for tick in range(12):
        now=tick*112
        for ch,value in enumerate([700,600,600] if tick<6 else values):
            bridge.publish(ch, 1 if tick<6 else int(valid), value, now)
        bridge.read(now)


def run():
    bridge=FirmwareBridge()
    try:
        for us in (299,300,301,350,450,451):
            prime(bridge,[us,600,600])
            bridge.profile=0
            assert bridge.guard(1)==(0 if us>450 else 2)
            bridge.profile=1
            assert bridge.guard(1)==(0 if us>300 else 2)
        for profile in (0,1):
            bridge.profile=profile
            for values in ([200,600,600],[150,600,600],[700,800,900]):
                prime(bridge,values)
                assert all(bridge.guard(a)==2 for a in range(4))
            prime(bridge,[700,800,600])
            assert bridge.guard(1)==2 and bridge.guard(2)==2 and bridge.guard(3)==0
            prime(bridge,[700,600,900])
            assert bridge.guard(1)==2 and bridge.guard(2)==0 and bridge.guard(3)==2
            for values in ([700,0,600],[700,1000,600],[700,600,4095]):
                prime(bridge,values)
                assert all(bridge.guard(a)==1 for a in range(4))
            prime(bridge,[700,600,600],False)
            assert all(bridge.guard(a)==1 for a in range(4))
            assert bridge.turn_limit_ms==1500 and bridge.settle_ms==150
        core=RcCarEnvironment.__new__(RcCarEnvironment)
        core.bridge=bridge;core.cfg={"guard_profile":"clearance_v1"}
        prime(bridge,[700,800,600])
        assert core._recoverable_block(bridge.guard(1),1)
        prime(bridge,[150,600,600])
        assert not core._recoverable_block(bridge.guard(1),1)
        core.cfg["guard_profile"]="strict"
        prime(bridge,[700,800,600])
        assert not core._recoverable_block(bridge.guard(1),1)
        print("Guard boundaries passed: 450/300 mm, 200 mm emergency, both IR near, one-side turn, invalid/stale data, strict latch.")
    finally:
        bridge.close()


if __name__=="__main__":
    run()
