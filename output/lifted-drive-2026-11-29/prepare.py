from pathlib import Path
import difflib,json
out=Path(__file__).resolve().parent
root=out.parents[1];tc=root.parent/'TC275_test'
entries=[]
def edit(name,target,changes):
    b=target.read_bytes();old=b.decode('utf-8').replace('\r\n','\n');new=old
    (out/(name+'.before')).write_bytes(b)
    for a,z in changes:
        assert new.count(a)==1,(name,a)
        new=new.replace(a,z)
    eol='\r\n' if b'\r\n' in b else '\n'
    (out/name).write_bytes(new.replace('\n',eol).encode('utf-8'))
    (out/(name+'.diff')).write_bytes(''.join(difflib.unified_diff(old.splitlines(True),new.splitlines(True),fromfile=name+'.before',tofile=name)).encode('utf-8'))
    entries.append(dict(source=name,target=str(target),backup=name+'.before'))
edit('WiredProtocol.h',tc/'WiredProtocol.h',[
    ('WP_CAN_ERROR = 6, WP_SENSOR_NOT_READY = 7 };','WP_CAN_ERROR = 6, WP_SENSOR_NOT_READY = 7,\n       WP_BENCH_LOCKED = 8, WP_OBSTACLE = 9 };'),
    ('unsigned int duty, armed, reason, length, discard;','unsigned int duty, armed, reason, length, discard, bench_enabled;'),
    ('        else if (!strcmp(p->line, "ARM"))',
'''        else if (!strcmp(p->line, "BENCH ON") || !strcmp(p->line, "BENCH OFF"))
        {
            WP_Stop(p, WP_OK); /* Mode changes always stop; never ARM/renew lease. */
            p->bench_enabled = !strcmp(p->line, "BENCH ON");
            ++p->status_count;
        }
        else if (!strcmp(p->line, "ARM"))''')])
can=(tc/'CanBenchTc275.h').read_text(encoding='utf-8')
start=can.index('static void CanBench_EnforceStop(void)')
end=can.index('static void CanBench_Report(void)')
edit('CanBenchTc275.h',tc/'CanBenchTc275.h',[(can[start:end],'')])
edit('Cpu0_Main.c',tc/'Cpu0_Main.c',[
    ('B3 CAN sensor monitoring: no motor output is authorized.', 'Lifted-wheel bench only: explicit mode + ARM + healthy sensors authorize output.'),
    ('#include "ObstacleTc275.h"','#include "ObstacleTc275.h"\n#include "BenchDriveTc275.h"'),
    ('        CanBench_EnforceStop();','        BenchDrive_Service();'),
    ('        Obstacle_Report();','        Obstacle_Report();\n        BenchDrive_Report();')])
edit('tc275-d1-console.ps1',root/'tools/tc275-d1-console.ps1',[
    ('param([string]$PortName, [switch]$ListPorts)','param([string]$PortName, [switch]$ListPorts, [switch]$LiftedTest)'),
    ('$serialLink.Write("`nSTOP`nMOTOR A`nSTATUS`n")',
'''$serialLink.Write("`nSTOP`nBENCH OFF`nMOTOR A`nSTATUS`n")
    if ($LiftedTest) { $serialLink.Write("BENCH ON`nSTATUS`n") }'''),
    ("Write-Host 'Obstacle monitor. Motor battery OFF. Motor ARM/PWM blocked (E6=no CAN, E7=drive permission unavailable).'",
'''if ($LiftedTest) {
        Write-Host 'LIFTED-WHEEL TEST ONLY. Secure the chassis with all wheels clear. GATE R1 + explicit 2/5 permits motion.'
    } else { Write-Host 'Monitor only. Motor mode locked. Use -LiftedTest only for secured, raised wheels.' }'''),
    ("Write-Host 'Selection stops ALL motors. K queries CAN. 5 checks rejection; keep motor battery disconnected.'",
     "Write-Host 'Selection stops ALL motors. G queries eligibility. E6=CAN E7=sensor unknown E8=bench locked E9=near obstacle.'"),
    ('O=obstacle snapshot  K=CAN status  V=sensor snapshot  2/5=verify motor rejection',
     'G=drive eligibility  O=obstacle snapshot  K=CAN status  V=sensor snapshot  2/5=25/50% start'),
    ('                    if (-not $motorConfirmed) {',
'''                    if (-not $LiftedTest) {
                        Write-Warning 'Motor mode locked. Start this script with -LiftedTest for raised-wheel testing.'
                    } elseif (-not $motorConfirmed) {'''),
    ("                'O' {", "                'G' { $serialLink.Write(\"STATUS`n\"); Write-Host 'GATE B=bench mode R=eligible E=block reason. R1 never starts motors by itself.' }\n                'O' {"),
    ('E5=sequence. Motors remain locked.', 'E5=sequence. N/U blocks motion; F alone is not permission.'),
    ('CAN L1 E0 = fresh test link; motors remain locked', 'CAN L1 E0 = fresh heartbeat; use G for drive eligibility'),
    ('A([01]) E([0-7])$', 'A([01]) E([0-9])$'),
    ('                    if ($Matches[1] -ne $selectedMotor) {',
'''                    if ($Matches[4] -ne '0') {
                        $quiet = $true
                        Write-Warning ('Motor stopped/rejected: E' + $Matches[4] + '. Repeats paused. Restore the cause, check G, then press 2/5 to start explicitly.')
                    }
                    if ($Matches[1] -ne $selectedMotor) {'''),
    ('$serialLink.Write("`nSTOP`n"); Start-Sleep', '$serialLink.Write("`nSTOP`nBENCH OFF`n"); Start-Sleep')])
p=out/'BenchDriveTc275.h';p.write_bytes(p.read_text(encoding='utf-8').replace('\r\n','\n').replace('\n','\r\n').encode('utf-8'))
entries.append(dict(source=p.name,target=str(tc/p.name),backup=None))
for name in ['ObstacleMonitor.h','ObstacleTc275.h','SensorCanTc275.h','SensorCanProtocol.h','CanBenchProtocol.h']:
    (out/name).write_bytes((tc/name).read_bytes())
(out/'manifest.json').write_text(json.dumps(entries,indent=2),encoding='utf-8')
print('Prepared five firmware/console files; live projects unchanged.')
