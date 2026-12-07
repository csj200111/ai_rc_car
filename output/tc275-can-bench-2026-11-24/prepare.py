from pathlib import Path
import difflib
import json
import re

out = Path(__file__).resolve().parent
root = out.parents[1]
tc = root.parent / 'TC275_test'
stm = Path('C:/stm32/RC_Car_F103RB')
vendor = Path('C:/Users/csj20/STM32Cube/Repository/STM32Cube_FW_F1_V1.8.7/Drivers/STM32F1xx_HAL_Driver')
manifest = []

def original(path, stage):
    backup = out / (stage + '.before')
    if not backup.exists():
        backup.write_bytes(path.read_bytes())
    return backup.read_bytes().decode('utf-8').replace('\r\n', '\n')

def save(path, stage, old, new):
    assert old != new, stage
    raw = (out / (stage + '.before')).read_bytes()
    newline = '\r\n' if b'\r\n' in raw else '\n'
    (out / stage).write_bytes(new.replace('\n', newline).encode('utf-8'))
    (out / (stage + '.diff')).write_text(''.join(difflib.unified_diff(
        old.splitlines(True), new.splitlines(True), fromfile=stage+'.before', tofile=stage)), encoding='utf-8')
    manifest.append(dict(source=stage, target=str(path), backup=stage+'.before'))

old = original(tc / 'WiredProtocol.h', 'WiredProtocol.h')
s = old.replace('WP_NOT_ARMED = 4, WP_HARDWARE_ERROR = 5',
                'WP_NOT_ARMED = 4, WP_HARDWARE_ERROR = 5,\n       WP_CAN_ERROR = 6, WP_SENSOR_NOT_READY = 7')
s = s.replace('uint32_t valid_count, invalid_count, timeout_count;',
              'uint32_t valid_count, invalid_count, timeout_count, status_count;')
s = s.replace('/* Does not refresh the control lease. */',
              '/* Does not refresh the control lease. Also requests CAN diagnostics. */\n            ++p->status_count;')
save(tc / 'WiredProtocol.h', 'WiredProtocol.h', old, s)

old = original(tc / 'Cpu0_Main.c', 'Cpu0_Main.c')
s = old.replace('Wheels must be raised. CAN/sensor supervision is not implemented.',
                'B2 CAN bench: diagnostic packets do not authorize any motor output.')
s = s.replace('static boolean Wired_Init(void)', '#include "CanBenchTc275.h"\n\nstatic boolean Wired_Init(void)', 1)
s = s.replace('    while(1)\n', '    CanBench_Init();\n    while(1)\n', 1)
s = s.replace('        Wired_Service();', '        Wired_Service();\n        CanBench_Service();\n        CanBench_EnforceStop();', 1)
s = s.replace('        Wired_Report();', '        Wired_Report();\n        CanBench_Report();', 1)
save(tc / 'Cpu0_Main.c', 'Cpu0_Main.c', old, s)

old = original(tc / '.cproject', 'tc275.cproject')
can_paths = {'Libraries/iLLD/TC27D/Tricore/Multican',
             'Libraries/iLLD/TC27D/Tricore/Multican/Std',
             'Libraries/iLLD/TC27D/Tricore/Multican/Can'}
s = re.sub(r'excluding="([^"]*)"', lambda m: 'excluding="' + '|'.join(
    p for p in m.group(1).split('|') if p not in can_paths) + '"', old)
save(tc / '.cproject', 'tc275.cproject', old, s)

old = original(stm / 'Core/Src/main.c', 'stm32-main.c')
s = old.replace('/* USER CODE BEGIN Includes */', '/* USER CODE BEGIN Includes */\n#include "CanBenchStm32.h"', 1)
s = s.replace('  HAL_Delay(100U);', '  CANBench_Init();\n  CANBench_Wait(100U);', 1)
s = s.replace('    Ultra_Publish(Ultra_Measure());', '    CANBench_Service();\n    Ultra_Publish(Ultra_Measure());', 1)
s = s.replace('    HAL_Delay(ULTRA_INTERVAL_MS);', '    CANBench_Wait(ULTRA_INTERVAL_MS);', 1)
s = s.replace('Break on HAL_Delay below to inspect the completed ultrasonic and both IR samples.',
              'Use Live Expressions for samples; halting this CPU also pauses CAN updates.')
save(stm / 'Core/Src/main.c', 'stm32-main.c', old, s)

old = original(stm / 'Core/Inc/stm32f1xx_hal_conf.h', 'stm32f1xx_hal_conf.h')
s = old.replace('/*#define HAL_CAN_MODULE_ENABLED   */', '#define HAL_CAN_MODULE_ENABLED')
save(stm / 'Core/Inc/stm32f1xx_hal_conf.h', 'stm32f1xx_hal_conf.h', old, s)

old = original(root / 'tools/tc275-d1-console.ps1', 'tc275-d1-console.ps1')
s = old.replace('D1/D2 four-motor bench test. Raise wheels. AB=front pair, RB=rear pair, ALL=four motors. No CAN/sensor stop.',
                'B2 CAN bench. Motor battery OFF. Firmware blocks motor ARM/PWM (E6=no CAN, E7=test-only data).')
s = s.replace('Selection stops ALL motors. Wait for stopped confirmation, then press 5.',
              'Selection stops ALL motors. K queries CAN. 5 checks rejection; keep motor battery disconnected.')
s = s.replace('2=25%  5=50%', 'K=CAN status  2/5=verify motor rejection')
s = s.replace("                'T' {", "                'K' { $serialLink.Write(\"STATUS`n\"); Write-Host 'Request CAN status (CAN L1 E0 = fresh test link; motors remain locked).' }\n                'T' {", 1)
s = s.replace('E([0-5])', 'E([0-7])')
save(root / 'tools/tc275-d1-console.ps1', 'tc275-d1-console.ps1', old, s)

for name, destinations in [
    ('CanBenchProtocol.h', [tc / 'CanBenchProtocol.h', stm / 'Core/Inc/CanBenchProtocol.h']),
    ('CanBenchTc275.h', [tc / 'CanBenchTc275.h']),
    ('CanBenchStm32.h', [stm / 'Core/Inc/CanBenchStm32.h'])]:
    # New firmware headers use the CRLF convention of both existing projects.
    content = (out / name).read_text(encoding='utf-8')
    (out / name).write_bytes(content.replace('\n', '\r\n').encode('utf-8'))
    for destination in destinations:
        manifest.append(dict(source=name, target=str(destination), backup=None))

for suffix in ['Src/stm32f1xx_hal_can.c', 'Inc/stm32f1xx_hal_can.h']:
    name = Path(suffix).name
    (out / name).write_bytes((vendor / suffix).read_bytes())
    manifest.append(dict(source=name, target=str(stm / 'Drivers/STM32F1xx_HAL_Driver' / suffix), backup=None))

(out / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
print('Prepared both firmware projects and console; live files not changed.')
