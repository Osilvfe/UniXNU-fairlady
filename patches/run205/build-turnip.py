import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
BASE = ROOT / 'out/build-support/run199'
SUPPORT = ROOT / 'out/build-support/run205'
ANALYSIS = ROOT / 'out/current/run205/analysis'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    SUPPORT.mkdir(exist_ok=True)
    (SUPPORT / 'tmp').mkdir(exist_ok=True)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    before = json.loads((PATCH / 'reference/turnip-inputs.json').read_text())
    original = BASE / 'mesa/src/freedreno/vulkan/tu_knl_darwin.cc'
    assert digest(original) == before['source_sha256']
    assert digest(BASE / 'mesa-source.json') == before['mesa_manifest_sha256']
    assert digest(BASE / 'turnip-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib') == before['library_sha256']
    for name, expected in before['objects'].items():
        assert digest(BASE / 'turnip-ios' / name) == expected, name
    build = SUPPORT / 'turnip-ios'
    stamp = SUPPORT / 'build-report.json'
    source_hashes = {str(path.relative_to(ROOT)): digest(path) for path in
                     (PATCH / 'TurnipBootTrace.h', PATCH / 'turnip-boot-error.patch', PATCH / 'reference/tu_knl_darwin.cc',
                      PATCH / 'reference/turnip-compile.json', PATCH / 'reference/turnip-link.json', PATCH / 'reference/turnip-inputs.json')}
    library = build / 'src/freedreno/vulkan/libvulkan_freedreno.dylib'
    if stamp.exists():
        report = json.loads(stamp.read_text())
        assert report['source_sha256'] == source_hashes and report['library_sha256'] == digest(library)
        (ANALYSIS / 'turnip-build.json').write_text(json.dumps(report, indent=2) + '\n')
        return report
    if build.exists():
        raise ValueError('Refuse unidentified Run205 renderer tree')
    shutil.copytree(BASE / 'turnip-ios', build, symlinks=True)
    (SUPPORT / 'mesa').symlink_to(BASE / 'mesa', target_is_directory=True)
    source = SUPPORT / 'source'
    source.mkdir()
    shutil.copy2(PATCH / 'reference/tu_knl_darwin.cc', source / 'tu_knl_darwin.cc')
    subprocess.run(['git', 'apply', '--directory=' + str(source.relative_to(ROOT)),
                    str(PATCH / 'turnip-boot-error.patch')], cwd=ROOT, check=True)
    recipe = json.loads((PATCH / 'reference/turnip-compile.json').read_text())
    arguments = shlex.split(recipe['command'])
    assert arguments.count(recipe['file']) == 1
    arguments[arguments.index(recipe['file'])] = str(source / 'tu_knl_darwin.cc')
    arguments[1:1] = ['-I' + str(PATCH)]
    environment = dict(os.environ, TMPDIR=str(SUPPORT / 'tmp'))
    with (ANALYSIS / 'turnip-compile.log').open('wb') as output:
        subprocess.run(arguments, cwd=build, env=environment, stdout=output, stderr=subprocess.STDOUT, check=True)
    link = shlex.split(json.loads((PATCH / 'reference/turnip-link.json').read_text()))
    with (ANALYSIS / 'turnip-link.log').open('wb') as output:
        subprocess.run(link, cwd=build, env=environment, stdout=output, stderr=subprocess.STDOUT, check=True)
    replaced = recipe['output']
    for name, expected in before['objects'].items():
        assert digest(BASE / 'turnip-ios' / name) == expected, name
        if name != replaced:
            assert digest(build / name) == expected, name
    assert digest(original) == before['source_sha256']
    assert digest(BASE / 'turnip-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib') == before['library_sha256']
    report = dict(real_arm64_turnip_object_recompiled_and_dylib_relinked=True,
        no_gpu_abi_or_vm_permission_change=True, source_sha256=source_hashes,
        compiled_source=str((source / 'tu_knl_darwin.cc').relative_to(ROOT)),
        compiled_source_sha256=digest(source / 'tu_knl_darwin.cc'),
        library_sha256=digest(library), original_library_and_all_other_objects_unchanged=True,
        replaced_object=replaced, unchanged_objects=len(before['objects']) - 1,
        compile_command=arguments, link_command=link, hardware_tested=False)
    stamp.write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'turnip-build.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
