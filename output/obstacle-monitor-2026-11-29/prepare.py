from pathlib import Path
import difflib, json
out = Path(__file__).resolve().parent
root = out.parents[1]
tc = root.parent / 'TC275_test'
entries = []
def edit(name, target, changes):
    before = target.read_bytes()
    (out / (name + '.before')).write_bytes(before)
    old = before.decode('utf-8')
    text = old.replace('\r\n', '\n')
    for a, b in changes:
        assert text.count(a) == 1, (name, a)
        text = text.replace(a,b)
    eol = '\r\n' if b'\r\n' in before else '\n'
    (out/name).write_bytes(text.replace('\n',eol).encode('utf-8'))
    (out/(name+'.diff')).write_bytes(''.join(difflib.unified_diff(old.replace('\r\n','\n').splitlines(True),text.splitlines(True),fromfile=name+'.before',tofile=name)).encode('utf-8'))
    entries.append(dict(source=name,target=str(target),backup=name+'.before'))
edit('Cpu0_Main.c',tc/'Cpu0_Main.c',[
    ('#include "CanBenchTc275.h"','#include "CanBenchTc275.h"\n#include "ObstacleTc275.h"'),
    ('        SensorCan_Service();','        SensorCan_Service();\n        Obstacle_Service();'),
    ('        SensorCan_Report();','        SensorCan_Report();\n        Obstacle_Report();')])
edit('WiredProtocol.h',tc/'WiredProtocol.h',[
    ('status_count, sensor_status_count;','status_count, sensor_status_count, obstacle_status_count;'),
    ('        else if (!strcmp(p->line, "SENSORS"))',
     '        else if (!strcmp(p->line, "OBSTACLE"))\n        {\n            ++p->obstacle_status_count; /* Query only: no ARM or lease renewal. */\n        }\n        else if (!strcmp(p->line, "SENSORS"))')])
edit('tc275-d1-console.ps1',root/'tools/tc275-d1-console.ps1',[
    ("B3 CAN sensors. Motor battery OFF.","Obstacle monitor. Motor battery OFF."),
    ('K=CAN status  V=sensor snapshot','O=obstacle snapshot  K=CAN status  V=sensor snapshot'),
    ("                'V' {", "                'O' { $serialLink.Write(\"OBSTACLE`n\"); Write-Host 'Obstacle snapshot: N=near, F=far, U=unknown. E0=stable E1=sensor E2=range E3=confirm E4=band E5=sequence. Motors remain locked.' }\n                'V' {")])
for name in ['ObstacleMonitor.h','ObstacleTc275.h']:
    p = out/name
    p.write_bytes(p.read_text(encoding='utf-8').replace('\r\n','\n').replace('\n','\r\n').encode('utf-8'))
    entries.append(dict(source=name,target=str(tc/name),backup=None))
for name in ['SensorCanTc275.h','SensorCanProtocol.h','CanBenchTc275.h','CanBenchProtocol.h']:
    (out/name).write_bytes((tc/name).read_bytes())
(out/'manifest.json').write_text(json.dumps(entries,indent=2),encoding='utf-8')
print('Prepared five files; live projects unchanged.')
