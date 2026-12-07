from pathlib import Path
import csv, subprocess, json, statistics
out=Path(__file__).resolve().parent
root=out.parents[1]
old=root/'output/can-sensors-2026-11-27'
gcc=r'C:\msys64\ucrt64\bin\gcc.exe'
flags=[gcc,'-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function','-I',str(out)]
logs=[]
def run(args):
    r=subprocess.run(args,capture_output=True,text=True)
    print(r.stdout,end='');print(r.stderr,end=''); logs.append(r.stdout+r.stderr)
    r.check_returncode()
def ctest(name):
    run(flags+[str(out/(name+'.c')),'-o',str(out/(name+'.exe'))]);run([str(out/(name+'.exe'))])
ctest('test_obstacle')
# Reuse actual receiver and UART fake hardware; add obstacle integration checks.
tc=(old/'test_tc.c').read_text(encoding='utf-8').replace('#include "SensorCanTc275.h"','#include "SensorCanTc275.h"\n#include "ObstacleTc275.h"')
extra=r'''
    memset(sensorCanRx,0,sizeof(sensorCanRx));
    ticks=1000; can_bench_link_ok=1;
    for(unsigned q=10;q<13;++q) {
        ticks+=100;
        incoming(0,q,400,400,1); incoming(1,q,640,640,1); incoming(2,q,705,705,1);
        SensorCan_Service(); Obstacle_Service();
    }
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_FAR);
    unsigned lease=wiredProtocol.last_command;
    const char *obs="OBSTACLE\n";
    while(*obs) WP_Byte(&wiredProtocol,(unsigned char)*obs++,ticks);
    assert(wiredProtocol.obstacle_status_count==1 && !wiredProtocol.armed && !wiredProtocol.duty && wiredProtocol.last_command==lease);
    txFill=16; Obstacle_Report(); assert(obstacleReportLine==0);
    incoming(0,13,150,150,1); incoming(1,13,837,837,1); incoming(2,13,951,951,1);
    SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_NEAR);
    /* Pending report is the original coherent FAR snapshot despite new NEAR data. */
    const char *farReport[]={"OBS US F E0\n","OBS IL F E0\n","OBS IR F E0\n"};
    for(unsigned c=0;c<3;++c) { txFill=0; Obstacle_Report(); assert(!strcmp(uartText,farReport[c])); }
    ticks+=500; SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_UNKNOWN && obstacle_reason[c]==OM_SENSOR);
    incoming(0,14,400,400,1); SensorCan_Service(); Obstacle_Service();
    for(unsigned i=0;i<1000;++i) Obstacle_Service();
    assert(obstacle_state[0]==OM_UNKNOWN && obstacleState[0].farCount==1);
    for(unsigned q=15;q<17;++q) { incoming(0,q,400,400,1); SensorCan_Service(); Obstacle_Service(); }
    assert(obstacle_state[0]==OM_FAR && obstacle_state[1]==OM_UNKNOWN);
    incoming(0,17,0,0,3); SensorCan_Service(); Obstacle_Service(); assert(obstacle_state[0]==OM_UNKNOWN);
    can_bench_link_ok=0; SensorCan_Service(); Obstacle_Service();
    for(unsigned c=0;c<3;++c) assert(obstacle_state[c]==OM_UNKNOWN);
    can_bench_link_ok=1;
    for(unsigned q=1;q<4;++q) { incoming(0,q,400,400,1); SensorCan_Service(); Obstacle_Service(); }
    assert(obstacle_state[0]==OM_FAR);
    ++wiredProtocol.obstacle_status_count;
    const char *mixed[]={"OBS US F E0\n","OBS IL U E1\n","OBS IR U E1\n"};
    for(unsigned c=0;c<3;++c) { txFill=5; Obstacle_Report(); assert(txFill==5); txFill=0; Obstacle_Report(); assert(!strcmp(uartText,mixed[c])); }
    puts("PASS actual sensor-to-obstacle service: stale/error/link loss/reset, independent recovery, query without ARM/lease, coherent report and FIFO bound");
'''
tc=tc.replace('    return 0;',extra+'\n    return 0;')
(out/'test_tc.c').write_text(tc,encoding='utf-8');ctest('test_tc')
# Actual main-loop/guard regression: only mock the new read-only monitor calls.
motor=(old/'test_motor.py').read_text(encoding='utf-8')
motor=motor.replace('static void SensorCan_Report(void) {}', 'static void SensorCan_Report(void) {}\\nstatic void Obstacle_Service(void) {}\\nstatic void Obstacle_Report(void) {}')
(out/'test_motor.py').write_text(motor,encoding='utf-8')
(out/'test_protocol.c').write_bytes((old/'test_protocol.c').read_bytes())
run([r'C:\Python313\python.exe',str(out/'test_motor.py')])
# Replay all eight post-change CSVs with their recorded sequence numbers.
files=['20261129-175340-672-IL-20cm-3db9c318.csv','20261129-175425-894-IL-30cm-47c1280b.csv',
       '20261129-175444-127-IL-40cm-bf3fa485.csv','20261129-175515-517-IL-50cm-b7abcf4f.csv',
       '20261129-174909-377-IR-20cm-26674d73.csv','20261129-175006-621-IR-30cm-c6649e7b.csv',
       '20261129-175026-645-IR-40cm-704687e4.csv','20261129-174742-481-IR-50cm-30d9b1f6.csv']
replay=['#include <assert.h>\n#include <stdio.h>\n#include "ObstacleMonitor.h"\nint main(void) {']
summaries=[]
for file in files:
    matches=list((root/'output/ir-calibration').rglob(file))
    assert len(matches)==1, (file,matches)
    rows=list(csv.DictReader(matches[0].open(encoding='utf-8-sig')))
    channel=rows[0]['target_channel']; c=1 if channel=='IL' else 2
    assert len(rows)==20 and all(r['accepted']=='True' and r[channel+'_S']=='1' and r[channel+'_V']=='1' and r[channel+'_E']=='0' for r in rows)
    distance=int(rows[0]['reference_cm']); expected='OM_NEAR' if distance==20 else 'OM_FAR'
    replay.append('{ ObstacleState s={0};')
    for i,r in enumerate(rows):
        replay.append(f'OM_Step(&s,&obstacleConfig[{c}],1,{r[channel+"_R"]},{r[channel+"_F"]},{r[channel+"_Q"]});')
        if distance==20 or i>=2: replay.append(f'assert(s.state=={expected});')
        else: replay.append('assert(s.state==OM_UNKNOWN);')
    replay.append('}')
    vals=[int(r[channel+'_F']) for r in rows]
    summaries.append(dict(file=str(matches[0].relative_to(root)),channel=channel,cm=distance,count=len(vals),minimum=min(vals),median=statistics.median(vals),maximum=max(vals)))
replay.append('puts("PASS eight post-100uF CSV replays / 160 sampled observations (not continuous-stream or road validation)"); return 0; }')
(out/'test_replay.c').write_text('\n'.join(replay),encoding='utf-8');ctest('test_replay')
(out/'calibration-summary.json').write_text(json.dumps(summaries,indent=2),encoding='utf-8')
ps=(old/'test_console.ps1').read_text(encoding='utf-8')
ps=ps.replace("$key='V'; . $handleKey",'''$key='O'; . $handleKey
Assert-Test ($serialLink.Sent[$serialLink.Sent.Count-1] -eq "OBSTACLE`n" -and $command -eq 'STOP') 'O must only query.'
$reply='OBS IL F E0'; . $handleReply
Assert-Test ($selectedMotor -eq 'ALL' -and $command -eq 'STOP') 'Obstacle report must not arm.'
$key='V'; . $handleKey''')
(out/'test_console.ps1').write_text(ps,encoding='utf-8')
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(out/'test_console.ps1')])
(out/'checks.log').write_text(''.join(logs),encoding='utf-8')
print('All host checks passed. No target build/download or board actuation.')
