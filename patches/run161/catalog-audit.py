import hashlib
import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = DEVICE / 'patches'


def main():
    catalog = json.loads((PATCHES / 'catalog.json').read_text())
    paths = [entry['path'] for entry in catalog['files']]
    assert len(paths) == len(set(paths)), 'Duplicate catalog paths'
    selected = [entry for entry in catalog['files'] if entry['round'] == 'run161' or entry['path'] == 'README.md']
    actual = {str(path.relative_to(PATCHES)) for path in (PATCHES / 'run161').rglob('*')
              if path.is_file() and '__pycache__' not in path.parts}
    assert actual == {entry['path'] for entry in selected if entry['round']}
    for entry in selected:
        source = PATCHES / entry['path']
        assert source.is_file() and not source.is_symlink(), source
        raw = source.read_bytes()
        assert entry['bytes'] == len(raw) and entry['sha256'] == hashlib.sha256(raw).hexdigest(), source
    report = dict(catalog_entries=len(paths), run161_files=len(actual), hashes_and_sizes_valid=True,
                  boot_built=False, hardware_tested=False)
    output = DEVICE / 'out/current/run161/analysis'
    output.mkdir(parents=True, exist_ok=True)
    (output / 'catalog-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
