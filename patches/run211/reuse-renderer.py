import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
PREVIOUS = ROOT / 'out/current/run210'
CURRENT = ROOT / 'out/current/run211'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    pins = json.loads((PATCH / 'reference/renderer-reuse.json').read_text())
    for name, expected in pins.items():
        assert digest(ROOT / name) == expected, name
    user = CURRENT / 'user'
    shutil.copytree(PREVIOUS / 'user', user, dirs_exist_ok=True)
    for source in (PREVIOUS / 'user').rglob('*'):
        if source.is_file():
            name = str(source.relative_to(ROOT))
            assert digest(user / source.relative_to(PREVIOUS / 'user')) == pins[name], name
    renderer = json.loads((PREVIOUS / 'analysis/turnip-build.json').read_text())
    assert digest(ROOT / renderer['compiled_source']) == renderer['compiled_source_sha256']
    for name, expected in renderer['source_sha256'].items():
        assert digest(ROOT / name) == expected, name
    analysis = CURRENT / 'analysis'
    (analysis / 'turnip-build.json').write_text(json.dumps(renderer, indent=2) + '\n')
    (analysis / 'renderer-reuse.json').write_text(json.dumps(dict(
        unchanged_released_run210_user_files_and_renderer=True, pinned_inputs=pins,
        no_renderer_recompile_or_resign_this_round=True), indent=2) + '\n')
    print('Run210 real renderer, signed probe, trust and addon bytes reused', flush=True)


if __name__ == '__main__':
    main()
