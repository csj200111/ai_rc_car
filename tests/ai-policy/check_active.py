"""Compile the actual extracted CPU0 loop in AI mode using existing bench mocks."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[2]
source=root/'output/motor-calibration-2026-12-01/test_current_motor.c'
if not source.exists():
    raise SystemExit('Run tests/common-drive/run.py first')
text=source.read_text(encoding='utf-8')
text=text[:text.index('int main(void)')]+(root/'tests/ai-policy/active_cases.c').read_text()
out=root/'output/ai-integration-2026-12-07';out.mkdir(parents=True,exist_ok=True)
(out/'active.c').write_text(text,encoding='utf-8')
command=['C:/msys64/ucrt64/bin/gcc.exe','-std=c99','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function','-DAI_DRIVE_MODE=2',
         '-I',str(root/'tc275'),'-I',str(root/'tests/common-drive'),'-I',str(root/'tests/common-drive/flash-adapter'),
         '-I',str(root/'tc275/Libraries/Infra/Sfr/TC27D/_Reg'),str(out/'active.c'),'-lm','-o',str(out/'active.exe')]
log=[]
for cmd in (command,[str(out/'active.exe')]):
    r=subprocess.run(cmd,capture_output=True,text=True);log.append(r.stdout+r.stderr)
    print(log[-1],end='');(out/'active.log').write_text(''.join(log));r.check_returncode()
