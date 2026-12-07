from pathlib import Path
import difflib
import json

out = Path(__file__).resolve().parent
root = out.parents[1]
tc = root.parent / 'TC275_test'
stm = Path('C:/stm32/RC_Car_F103RB')
manifest = []

def original(path, name):
    before = out / (name + '.before')
    if not before.exists():
        before.write_bytes(path.read_bytes())
    return before.read_text(encoding='utf-8')

def save(path, name, old, new):
    assert old != new, name
    before = out / (name + '.before')
    nl = '\r\n' if b'\r\n' in before.read_bytes() else '\n'
    (out / name).write_bytes(new.replace('\n', nl).encode('utf-8'))
    (out / (name+'.diff')).write_text(''.join(difflib.unified_diff(
        old.splitlines(True),new.splitlines(True),fromfile=name+'.before',tofile=name)),encoding='utf-8')
    manifest.append(dict(source=name,target=str(path),backup=name+'.before'))

old = original(stm/'Core/Inc/CanBenchStm32.h','CanBenchStm32.h')
s = old.replace('static void CANBench_Init(void)', '#include "SensorCanStm32.h"\n\nstatic void CANBench_Init(void)',1)
s = s.replace('    stm_can_ack_ok = canBenchAck.healthy;',
              '    SensorCan_Send();\n    stm_can_ack_ok = canBenchAck.healthy;',1)
save(stm/'Core/Inc/CanBenchStm32.h','CanBenchStm32.h',old,s)

old = original(stm/'Core/Src/main.c','stm32-main.c')
s = old.replace('    Ultra_Publish(Ultra_Measure());\n    IR_SampleBoth();',
'''    if (stm_sensor_measure_enabled)
    {
      Ultra_Publish(Ultra_Measure());
      IR_SampleBoth();
    }''',1)
s = s.replace('  ultra_sample_count++;',
'''  ultra_sample_count++;
  SensorCan_Publish(SC_US, (unsigned int)result.status, result.distance_mm, ultra_updated_ms);''',1)
s = s.replace('  ir_left_sample_count++;',
'''  ir_left_sample_count++;
  SensorCan_Publish(SC_IL, (unsigned int)left.status, left.raw, left_ms);''',1)
s = s.replace('  ir_right_sample_count++;',
'''  ir_right_sample_count++;
  SensorCan_Publish(SC_IR, (unsigned int)right.status, right.raw, right_ms);''',1)
save(stm/'Core/Src/main.c','stm32-main.c',old,s)

old = original(tc/'CanBenchTc275.h','CanBenchTc275.h')
s = old.replace('static void CanBench_Init(void)', '#include "SensorCanTc275.h"\n\nstatic void CanBench_Init(void)',1)
s = s.replace('    can_bench_ready = 1;', '    if (!SensorCan_InitRx()) return;\n    can_bench_ready = 1;',1)
s = s.replace('B2 has no valid sensor data. A healthy diagnostic link still cannot ARM.',
              'B3 observes measurements only. Sensor-based drive authorization is not implemented.')
save(tc/'CanBenchTc275.h','CanBenchTc275.h',old,s)

old = original(tc/'Cpu0_Main.c','Cpu0_Main.c')
s = old.replace('B2 CAN bench: diagnostic packets do not authorize any motor output.',
              'B3 CAN sensor monitoring: no motor output is authorized.')
s = s.replace('        CanBench_Service();', '        CanBench_Service();\n        SensorCan_Service();',1)
s = s.replace('        CanBench_Report();', '        CanBench_Report();\n        SensorCan_Report();',1)
save(tc/'Cpu0_Main.c','Cpu0_Main.c',old,s)

old = original(tc/'WiredProtocol.h','WiredProtocol.h')
s = old.replace('timeout_count, status_count;', 'timeout_count, status_count, sensor_status_count;')
s = s.replace('        else if (!strcmp(p->line, "PWM 25")',
'''        else if (!strcmp(p->line, "SENSORS"))
        {
            ++p->sensor_status_count; /* Query only: never refreshes ARM/command lease. */
        }
        else if (!strcmp(p->line, "PWM 25")''',1)
save(tc/'WiredProtocol.h','WiredProtocol.h',old,s)

old = original(root/'tools/tc275-d1-console.ps1','tc275-d1-console.ps1')
s = old.replace('B2 CAN bench. Motor battery OFF. Firmware blocks motor ARM/PWM (E6=no CAN, E7=test-only data).',
              'B3 CAN sensors. Motor battery OFF. Motor ARM/PWM blocked (E6=no CAN, E7=drive permission unavailable).')
s = s.replace('K=CAN status  2/5=', 'K=CAN status  V=sensor snapshot  2/5=')
s = s.replace("                'K' {", "                'V' { $serialLink.Write(\"SENSORS`n\"); Write-Host 'Sensor snapshot: US=mm, IL/IR=ADC counts. R=raw, F=median, S=status, V=valid sample/filter, E=health, Q=sequence.' }\n                'K' {",1)
save(root/'tools/tc275-d1-console.ps1','tc275-d1-console.ps1',old,s)

for name, destinations in [
    ('SensorCanProtocol.h',[tc/'SensorCanProtocol.h',stm/'Core/Inc/SensorCanProtocol.h']),
    ('SensorCanStm32.h',[stm/'Core/Inc/SensorCanStm32.h']),
    ('SensorCanTc275.h',[tc/'SensorCanTc275.h'])]:
    content=(out/name).read_text(encoding='utf-8')
    (out/name).write_bytes(content.replace('\n','\r\n').encode('utf-8'))
    for dest in destinations:
        manifest.append(dict(source=name,target=str(dest),backup=None))

# Unchanged shared heartbeat header is also available to host tests.
(out/'CanBenchProtocol.h').write_bytes((tc/'CanBenchProtocol.h').read_bytes())
(out/'manifest.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
print('Prepared B3 sensor transport. Live files not replaced.')
