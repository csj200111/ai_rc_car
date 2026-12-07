"""Timed and continuous PC AUTO trials against actual AI firmware loop via stdin/stdout mocks."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[2]
out=root/'output/ai-floor-2026-12-07';out.mkdir(parents=True,exist_ok=True)
source=(root/'output/motor-calibration-2026-12-01/test_current_motor.c').read_text(encoding='utf-8')
prefix=source[:source.index('int main(void)')]
transport=(root/'tests/common-drive/radio_sim.c').read_text()
transport=transport.replace('reset();routed(', 'reset();sensor_can_filtered[0]=2000;sensor_can_filtered[1]=sensor_can_filtered[2]=250;routed(')
transport=transport.replace('healthy();iteration();', 'healthy();sensor_can_filtered[0]=2000;sensor_can_filtered[1]=sensor_can_filtered[2]=250;iteration();')
# A stable forward input for testing PC duration removal without the real turn guard firing.
transport=transport.replace('else if(!strcmp(s,"!POLL\\n"))', 'else if(!strcmp(s,"!STRAIGHT\\n")) {healthy();sensor_can_filtered[0]=600;sensor_can_filtered[1]=300;sensor_can_filtered[2]=400;iteration();}\n        else if(!strcmp(s,"!POLL\\n"))')
transport=transport.replace('else if(!strcmp(s,"!POLL\\n"))', 'else if(!strcmp(s,"!INVALID\\n")) {sensor_can_valid[1]=0;iteration();}\n        else if(!strcmp(s,"!POLL\\n"))')
(out/'radio_ai_sim.c').write_text(prefix+transport,encoding='utf-8')
command=['C:/msys64/ucrt64/bin/gcc.exe','-std=c99','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',
         '-DAI_DRIVE_MODE=2','-I',str(root/'tc275'),'-I',str(root/'tests/common-drive'),
         '-I',str(root/'tests/common-drive/flash-adapter'),'-I',str(root/'tc275/Libraries/Infra/Sfr/TC27D/_Reg'),
         str(out/'radio_ai_sim.c'),'-lm','-o',str(out/'radio_ai_sim.exe')]
logs=[]
for cmd in (command,['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',
                     str(root/'tests/ai-policy/test_floor.ps1')]):
    result=subprocess.run(cmd,capture_output=True,text=True,timeout=60)
    logs.append(result.stdout+result.stderr);print(logs[-1],end='')
    (out/'checks.log').write_text(''.join(logs),encoding='utf-8');result.check_returncode()
