from pathlib import Path
import hashlib
import json
import shutil

stage = Path(__file__).resolve().parent
destination = Path('C:/stm32/RC_Car_F103RB').resolve()
archive = stage.parents[1] / 'output' / 'stm32-ultrasonic-2026-11-19'
manifest = json.loads((stage / 'original-hashes.json').read_text())

# Validate every original before replacing any file; preserve concurrent edits.
for name, expected in manifest.items():
    target = (destination / name).resolve()
    assert target.is_relative_to(destination)
    assert hashlib.sha256(target.read_bytes()).hexdigest() == expected, name
    assert not (archive / 'before' / name).exists(), 'Backup already exists: ' + name

for name in manifest:
    backup = archive / 'before' / name
    backup.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(destination / name, backup)
for name in manifest:
    shutil.copy2(stage / 'project' / name, destination / name)
    assert (destination / name).read_bytes() == (stage / 'project' / name).read_bytes()
shutil.copy2(stage / 'changes.diff', archive / 'changes.diff')
shutil.copy2(stage / 'build.log', archive / 'staged-build.log')
shutil.copy2(stage / 'original-hashes.json', archive / 'original-hashes.json')
print('Installed four files in', destination)
print('Originals and review diff:', archive)
