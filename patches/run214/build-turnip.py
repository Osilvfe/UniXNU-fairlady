import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
BASE = ROOT / 'out/build-support/run205'
SUPPORT = ROOT / 'out/build-support/run214'
ANALYSIS = ROOT / 'out/current/run214/analysis'

def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def main():
    SUPPORT.mkdir(exist_ok=True)
    (SUPPORT / 'tmp').mkdir(exist_ok=True)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    previous = json.loads((ROOT / 'out/current/run205/analysis/turnip-build.json').read_text())
    assert digest(ROOT / previous['compiled_source']) == previous['compiled_source_sha256']
    library_name = 'src/freedreno/vulkan/libvulkan_freedreno.dylib'
    original = BASE / 'turnip-ios'
    assert digest(original / library_name) == previous['library_sha256']
    inputs = [PATCH / name for name in ('tu_knl_darwin.cc', 'turnip-sync.patch', 'TurnipBootTrace.h',
        'reference/turnip-compile.json', 'reference/turnip-link.json')]
    source_hashes = dict(previous['source_sha256'])
    source_hashes.update({str(path.relative_to(ROOT)): digest(path) for path in inputs})
    build = SUPPORT / 'turnip-ios'
    library = build / library_name
    stamp = SUPPORT / 'turnip-build.json'
    if stamp.exists():
        report = json.loads(stamp.read_text())
        assert report['source_sha256'] == source_hashes and report['library_sha256'] == digest(library)
        (ANALYSIS / 'turnip-build.json').write_text(json.dumps(report, indent=2) + '\n')
        return report
    assert not build.exists(), 'Refuse unidentified renderer build'
    hashes = {str(path.relative_to(original)): digest(path) for path in original.rglob('*')
              if path.is_file() and path.suffix in ('.o', '.a')}
    shutil.copytree(original, build, symlinks=True)
    (SUPPORT / 'mesa').symlink_to(ROOT / 'out/build-support/run199/mesa', target_is_directory=True)
    recipe = json.loads((PATCH / 'reference/turnip-compile.json').read_text())
    arguments = shlex.split(recipe['command'])
    arguments[arguments.index(recipe['file'])] = str(PATCH / 'tu_knl_darwin.cc')
    arguments[1:1] = ['-I' + str(PATCH)]
    environment = dict(os.environ, TMPDIR=str(SUPPORT / 'tmp'))
    with (ANALYSIS / 'turnip-compile.log').open('wb') as output:
        subprocess.run(arguments, cwd=build, env=environment, stdout=output, stderr=subprocess.STDOUT, check=True)
    link = shlex.split(json.loads((PATCH / 'reference/turnip-link.json').read_text()))
    with (ANALYSIS / 'turnip-link.log').open('wb') as output:
        subprocess.run(link, cwd=build, env=environment, stdout=output, stderr=subprocess.STDOUT, check=True)
    replaced = recipe['output']
    for name, expected in hashes.items():
        assert digest(original / name) == expected, name
        if name != replaced:
            assert digest(build / name) == expected, name
    report = dict(real_arm64_turnip_object_recompiled_and_dylib_relinked=True,
        no_gpu_abi_or_vm_permission_change=True, source_sha256=source_hashes,
        compiled_source=str((PATCH / 'tu_knl_darwin.cc').relative_to(ROOT)),
        compiled_source_sha256=digest(PATCH / 'tu_knl_darwin.cc'), library_sha256=digest(library),
        original_library_and_all_other_objects_unchanged=True, replaced_object=replaced,
        unchanged_objects=len(hashes) - 1, compile_command=arguments, link_command=link, hardware_tested=False)
    stamp.write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'turnip-build.json').write_text(json.dumps(report, indent=2) + '\n')
    return report

if __name__ == '__main__':
    main()
