from pathlib import Path
import subprocess
out=Path(__file__).resolve().parent;root=out.parents[1]
old=root/'output/obstacle-monitor-2026-11-29'
gcc=r'C:\msys64\ucrt64\bin\gcc.exe'
logs=[]
def run(args):
    p=subprocess.run(args,capture_output=True,text=True)
    print(p.stdout,end='');print(p.stderr,end='');logs.append(p.stdout+p.stderr);p.check_returncode()
def ctest(name):
    run([gcc,'-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function','-I',str(out),str(out/(name+'.c')),'-o',str(out/(name+'.exe'))])
    run([str(out/(name+'.exe'))])
# Extract the live candidate motor functions/main loop; retain established GPIO/PWM stubs.
ns={'__file__':str(out/'test_motor.py')}
base=(root/'output/tc275-four-motor-2026-11-24/test_motor.py').read_text(encoding='utf-8')
exec(base.split('generated = stub+decls+functions+driver')[0],ns)
driver=ns['driver']+r'''
#include "SensorCanProtocol.h"
#include "ObstacleMonitor.h"
static uint32 can_bench_ready,can_bench_link_ok,can_bench_bus_off;
static uint32 sensor_can_valid[3],obstacle_state[3],obstacle_reason[3];
static void CanBench_Service(void) {} static void CanBench_Report(void) {}
static void SensorCan_Service(void) {} static void SensorCan_Report(void) {}
static void Obstacle_Service(void) {} static void Obstacle_Report(void) {}
#include "BenchDriveTc275.h"
'''
loop=ns['loop']
motor=ns['stub']+ns['decls']+ns['functions']+driver+ns['block']('static void Wired_Report(void)')
motor+='\nstatic void iteration(void) {\n'+loop[loop.index('{')+1:-1]+'\n}\n'+(out/'motor_cases.c').read_text(encoding='utf-8')
(out/'test_motor.c').write_text(motor,encoding='utf-8');ctest('test_motor')
tc=(old/'test_tc.c').read_text(encoding='utf-8')
tc=tc.replace('#include "ObstacleTc275.h"', '''#include "ObstacleTc275.h"
static uint32 can_bench_ready,can_bench_bus_off,motor_gpio_fault_latched,tc275_sync_timeout;
static int pwmTestReady=1,wiredReplyPending;
#include "BenchDriveTc275.h"''')
tc=tc.replace('    return 0;', (out/'sensor_cases.c').read_text(encoding='utf-8')+'\n    return 0;')
(out/'test_tc.c').write_text(tc,encoding='utf-8');ctest('test_tc')
for name,source in [('test_obstacle',old/'test_obstacle.c'),('test_replay',old/'test_replay.c'),
                    ('test_can',old/'test_protocol.c'),('test_wired',root/'tests/wired-control/test_protocol.c')]:
    (out/(name+'.c')).write_bytes(source.read_bytes());ctest(name)
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(out/'test_console.ps1')])
(out/'checks.log').write_text(''.join(logs),encoding='utf-8')
print('All host checks passed. No target build, download or hardware operation.')
