"""One-time, non-destructive import of both current firmware projects."""
from pathlib import Path
import hashlib
import json
import re
import shutil
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
AUDIT = Path(__file__).resolve().parent
SOURCES = {
    'tc275': ROOT.parent / 'TC275_test',
    'stm32': Path('C:/stm32/RC_Car_F103RB'),
}
EXCLUDED = {'Debug', 'Release', 'TriCore Debug (TASKING)',
            'TriCore Release (TASKING)', 'TriCore Debug (GCC)',
            'TriCore Release (GCC)', '.metadata', '.git'}

def sha(data):
    return hashlib.sha256(data).hexdigest()

for name, source in SOURCES.items():
    assert source.is_dir(), source
    assert not (ROOT / name).exists(), f'Destination already exists: {name}'

manifest = []
for name, source in SOURCES.items():
    for item in sorted(source.rglob('*')):
        relative = item.relative_to(source)
        if relative.parts[0] in EXCLUDED:
            continue
        assert not item.is_symlink() and not item.is_junction(), item
        if not item.is_file():
            continue
        destination = ROOT / name / relative
        before = item.read_bytes()
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(item, destination)
        assert destination.read_bytes() == before, destination
        assert item.read_bytes() == before, f'Source changed during copy: {item}'
        manifest.append({'source': str(item), 'target': str(destination),
                         'sha256_original': sha(before), 'sha256_final': sha(before)})

# Resolve the imported Eclipse project location, not workspace-dir/project-name.
launch = ROOT / 'tc275/TC275_test TriCore Debug (TASKING).launch'
data = launch.read_bytes()
data = data.replace(b'${workspace_loc}/TC275_test/', b'${workspace_loc:/TC275_test}/')
data = data.replace(SOURCES['tc275'].as_posix().encode(), (ROOT / 'tc275').as_posix().encode())
launch.write_bytes(data)
for entry in manifest:
    if Path(entry['target']) == launch:
        entry['sha256_final'] = sha(data)

# The old root ADS project remains for history. Exclude the two new projects
# and host-test output so accidental root builds cannot recursively compile them.
legacy = ROOT / '.cproject'
original = legacy.read_bytes()
(AUDIT / 'root.cproject.before').write_bytes(original)
def exclude(match):
    values = match[2].decode().split('|')
    for name in ('tc275', 'stm32', 'output', 'tests', 'tmp', 'tools'):
        if name not in values:
            values.append(name)
    return match[1] + '|'.join(values).encode() + match[3]
changed, count = re.subn(rb'(<entry excluding=")([^"]*)("[^>]*kind="sourcePath"[^>]*/>)',
                         exclude, original)
assert count == 4, count
legacy.write_bytes(changed)

for name in SOURCES:
    for pattern in ('.project', '.cproject', '*.launch', '.settings/*.xml'):
        for item in (ROOT / name).glob(pattern):
            ET.parse(item)
    for entry in manifest:
        if Path(entry['target']).is_relative_to(ROOT / name):
            assert sha(Path(entry['target']).read_bytes()) == entry['sha256_final']
            assert sha(Path(entry['source']).read_bytes()) == entry['sha256_original']
    project = ET.parse(ROOT / name / '.project').getroot()
    assert project.find('linkedResources') is None
    count = sum(Path(entry['target']).is_relative_to(ROOT / name) for entry in manifest)
    print(f'{name}: {count} files copied and SHA256 verified; XML valid')

ET.parse(legacy)
for name in ('CanBenchProtocol.h', 'SensorCanProtocol.h'):
    assert (ROOT / 'tc275' / name).read_bytes() == (ROOT / 'stm32/Core/Inc' / name).read_bytes()
print('Shared CAN protocol headers match across both projects')
assert b'${workspace_loc}/TC275_test' not in launch.read_bytes()
assert SOURCES['tc275'].as_posix().encode() not in launch.read_bytes()
(AUDIT / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
print('No target build, download, or hardware operation performed')
