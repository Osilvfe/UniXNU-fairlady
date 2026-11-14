import hashlib
import json
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = DEVICE / 'patches'


def main():
    catalog = json.loads((PATCHES / 'catalog.json').read_text())
    paths = [entry['path'] for entry in catalog['files']]
    assert len(paths) == len(set(paths)), 'Duplicate catalog paths'
    selected = [entry for entry in catalog['files']
                if entry['round'] in ('run148', 'run151', 'run152', 'run153', 'run154', 'run155', 'run156', 'run157', 'run158', 'run159', 'run160') or entry['path'] == 'README.md']
    for entry in selected:
        path = PATCHES / entry['path']
        assert path.is_file() and not path.is_symlink(), path
        raw = path.read_bytes()
        assert entry['bytes'] == len(raw), path
        assert entry['sha256'] == hashlib.sha256(raw).hexdigest(), path
    actual = {str(path.relative_to(PATCHES))
              for run in ('run148', 'run151', 'run152', 'run153', 'run154', 'run155', 'run156', 'run157', 'run158', 'run159', 'run160') for path in (PATCHES / run).rglob('*')
              if path.is_file() and '__pycache__' not in path.parts}
    assert actual == {entry['path'] for entry in selected if entry['round']}, 'Catalog coverage mismatch'
    unrelated_stale = []
    for entry in catalog['files']:
        if entry in selected:
            continue
        path = PATCHES / entry['path']
        if not path.is_file() or path.stat().st_size != entry['bytes'] or hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
            unrelated_stale.append(entry['path'])
    assert set(unrelated_stale) == {'run113/snapshot.py', 'run113/test.py', 'run115/snapshot.py'}
    report = dict(catalog_entries=len(paths), selected_entries=len(selected), duplicate_paths=False,
                  run148_and_run151_through_run160_complete=True, selected_hashes_and_sizes_valid=True,
                  preexisting_unrelated_stale_entries_preserved=unrelated_stale, hardware_tested=False)
    target = DEVICE / 'out/current/run160/analysis/catalog-audit.json'
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
