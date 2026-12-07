from pathlib import Path
import hashlib
import json
import shutil

stage = Path(__file__).resolve().parent
destination = Path('C:/stm32/RC_Car_F103RB').resolve()
archive = stage.parents[1] / 'output' / 'stm32-ir-left-2026-11-19'
manifest = json.loads((stage / 'original-hashes.json').read_text())
for name, expected in manifest.items():
    target = (destination / name).resolve()
    assert target.is_relative_to(destination)
    if expected is None:
        assert not target.exists(), 'New file appeared: ' + name
    else:
        assert hashlib.sha256(target.read_bytes()).hexdigest() == expected, 'Changed since read: ' + name
        assert not (archive / 'before' / name).exists(), 'Backup exists: ' + name

for name, expected in manifest.items():
    if expected is not None:
        backup = archive / 'before' / name
        backup.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(destination / name, backup)
for name in manifest:
    shutil.copy2(stage / 'project' / name, destination / name)
    assert (destination / name).read_bytes() == (stage / 'project' / name).read_bytes()
for source, target in [('changes.diff', 'changes.diff'), ('build.log', 'staged-build.log'),
                       ('original-hashes.json', 'original-hashes.json')]:
    shutil.copy2(stage / source, archive / target)
print('Installed left IR ADC support:', destination)
print('Backup and review files:', archive)
