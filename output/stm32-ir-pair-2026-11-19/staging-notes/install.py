from pathlib import Path
import hashlib
import json
import shutil

stage = Path(__file__).resolve().parent
target = Path('C:/stm32/RC_Car_F103RB/Core/Src/main.c')
archive = stage.parents[1] / 'output/stm32-ir-pair-2026-11-19'
expected = json.loads((stage / 'original-hashes.json').read_text())['Core/Src/main.c']
assert hashlib.sha256(target.read_bytes()).hexdigest() == expected, 'main.c changed since read'
backup = archive / 'before/Core/Src/main.c'
assert not backup.exists(), 'Backup already exists'
backup.parent.mkdir(parents=True, exist_ok=True)
shutil.copy2(target, backup)
shutil.copy2(stage / 'project/Core/Src/main.c', target)
assert target.read_bytes() == (stage / 'project/Core/Src/main.c').read_bytes()
for source, dest in [('changes.diff', 'changes.diff'), ('original-hashes.json', 'original-hashes.json'),
                     ('build.log', 'staged-build.log')]:
    shutil.copy2(stage / source, archive / dest)
print('Installed:', target)
print('Backup:', backup)
