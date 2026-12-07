"""Exercise current TC275 code with host GPIO/PWM/UART mocks; no target build."""
from pathlib import Path
import subprocess
import os
import sys

here = Path(__file__).resolve().parent
root = here.parents[1]
firmware = root / 'tc275'
out = root / 'output/motor-calibration-2026-12-01'
out.mkdir(parents=True, exist_ok=True)
source = (firmware / 'Cpu0_Main.c').read_text()

def block(marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

decls = source[source.index('/* CPU0-only diagnostics'):source.index('/* Writes LOW latches')]
functions = block('static uint32 PwmTest_MotorMask(uint32 selection)') + '\n'
functions += '\n'.join(block('static void '+name+'(void)') for name in
    ['Motor_StopAllGpio', 'PwmTest_Stop', 'PwmTest_ApplyRequest', 'Motor_ReadPinLevels'])
services = '''
#include "SensorCanProtocol.h"
#include "ObstacleMonitor.h"
static uint32 can_bench_ready,can_bench_link_ok,can_bench_bus_off;
static uint32 sensor_can_valid[3],sensor_can_filtered[3],obstacle_state[3],obstacle_reason[3];
static void CanBench_Service(void) {} static void CanBench_Report(void) {}
static void SensorCan_Service(void) {} static void SensorCan_Report(void) {}
static void Obstacle_Service(void) {} static void Obstacle_Report(void) {}
#include "AutoDriveTc275.h"
#include "BenchDriveTc275.h"
#include "DriveTelemetryTc275.h"
#include "MotorCalibrationTc275.h"
#include "flash_mock.h"
#include "CalibrationPersistenceTc275.h"
'''
loop = block('    while(1)')
test = (here/'stub.c').read_text()+decls+functions+(here/'driver.c').read_text()+services
test += block('static void Wired_Report(void)')
test += '\nstatic void iteration(void) {\n'+loop[loop.index('{')+1:-1]+'\n}\n'
test += (here/'legacy_cases.c').read_text() + (here/'calibration_cases.c').read_text() + (here/'radio_cases.c').read_text() + (here/'auto_cases.c').read_text() + (here/'storage_cases.c').read_text() + (here/'drive_cases.c').read_text()
(out/'test_current_motor.c').write_text(test, encoding='utf-8')
radio_out = root / 'output/hc12-2026-12-01'
radio_out.mkdir(parents=True, exist_ok=True)
sim = test[:test.index('int main(void)')] + (here/'radio_sim.c').read_text()
(radio_out/'radio_sim.c').write_text(sim, encoding='utf-8')
adapter = (firmware/'RadioControlTc275.h').read_text()
uart_test = (here/'radio_uart_stub.c').read_text()
uart_test += adapter[adapter.index('static boolean radioReady;'):adapter.index('static boolean Radio_Init')]
uart_test += adapter[adapter.index('static void Radio_Service'):adapter.rindex('#endif')]
uart_test += block('static void Wired_Service(void)') + (here/'radio_uart_cases.c').read_text()
(radio_out/'test_radio_uart.c').write_text(uart_test, encoding='utf-8')
gcc = os.environ.get('HOST_CC', r'C:\msys64\ucrt64\bin\gcc.exe')
logs = []

def run(args):
    result = subprocess.run(args, capture_output=True, text=True)
    print(result.stdout, end=''); print(result.stderr, end='')
    logs.append(result.stdout+result.stderr)
    result.check_returncode()

for src, name in [(out/'test_current_motor.c','test_current_motor'),
                  (here/'test_flash_adapter.c','test_flash_adapter'),
                  (here/'test_storage.c','test_storage'),
                  (here/'test_obstacle_range.c','test_obstacle_range'),
                  (radio_out/'test_radio_uart.c','test_radio_uart'),
                  (root/'tests/wired-control/test_protocol.c','test_current_protocol')]:
    run([gcc,'-DAI_DRIVE_MODE=1','-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function',
         '-I',str(firmware),'-I',str(here),'-I',str(here/'flash-adapter'),
         '-I',str(firmware/'Libraries/Infra/Sfr/TC27D/_Reg'),str(src),'-lm','-o',str(out/(name+'.exe'))])
    run([str(out/(name+'.exe'))])
run([gcc,'-DAI_DRIVE_MODE=1','-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function','-I',str(firmware),'-I',str(here),
     str(radio_out/'radio_sim.c'),'-lm','-o',str(radio_out/'radio_sim.exe')])
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(here/'test_console.ps1')])
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(here/'test_profile.ps1')])
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(here/'test_radio.ps1')])
run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(here/'test_motion_measurement.ps1')])
run([sys.executable,'-B',str(root/'tests/ai-policy/check_floor.py')])
(out/'checks.log').write_text(''.join(logs),encoding='utf-8')
(radio_out/'checks.log').write_text(''.join(logs),encoding='utf-8')
print('All current-source host checks passed (B7/shadow mode); AI active checks: tests/ai-policy/check_active.py. No target build or serial port opened.')
