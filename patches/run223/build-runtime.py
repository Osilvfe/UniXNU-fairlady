import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
BASE = ROOT / 'out/build-support/run199'
SUPPORT = ROOT / 'out/build-support/run223'
ANALYSIS = ROOT / 'out/current/run223/analysis'

def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def main():
    SUPPORT.mkdir(exist_ok=True)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (SUPPORT / 'tmp').mkdir(exist_ok=True)
    inputs = [PATCH / name for name in ('FairladyMetalRuntime.rs', 'metal-bridge.rs', 'panic-record.rs')]
    inputs += [BASE / 'metal-bridge' / name for name in ('Cargo.lock', 'NMB_FIXTURE_AIR.air',
        'NMB_FC_AIR.air', 'NMB_SCANOUT_AIR.air')]
    inputs += [BASE / 'metal2vulkan-source.json']
    pins = {str(path.relative_to(ROOT)): digest(path) for path in inputs}
    tree = json.loads((BASE / 'metal2vulkan-source.json').read_text())
    for name, expected in tree['files'].items():
        assert digest(BASE / 'metal2vulkan' / name) == expected, name
    library = SUPPORT / 'cargo-target/aarch64-apple-ios/release/libfairlady_metal_bridge.a'
    stamp = SUPPORT / 'runtime-build.json'
    if stamp.exists():
        report = json.loads(stamp.read_text())
        assert report['pinned_inputs'] == pins and report['archive_sha256'] == digest(library)
        (ANALYSIS / 'runtime-build.json').write_text(json.dumps(report, indent=2) + '\n')
        return report
    target = SUPPORT / 'cargo-target'
    if target.exists():
        assert digest(library) == digest(BASE / 'cargo-target/aarch64-apple-ios/release/libfairlady_metal_bridge.a'), 'Refuse unidentified runtime build'
    else:
        subprocess.run(['cp', '-a', '--reflink=auto', str(BASE / 'cargo-target'), str(target)], check=True)
    runtime = SUPPORT / 'metal-bridge'
    runtime.mkdir(exist_ok=True)
    manifest = (BASE / 'metal-bridge/Cargo.toml').read_text().replace(
        str(ROOT / 'patches/run199/metal-bridge.rs'), str(PATCH / 'metal-bridge.rs'))
    (runtime / 'Cargo.toml').write_text(manifest)
    shutil.copy2(BASE / 'metal-bridge/Cargo.lock', runtime / 'Cargo.lock')
    sdk = BASE / 'ios-sdks/iPhoneOS16.5.sdk'
    clang = ROOT / 'out/linux-toolchain/llvm/bin/clang-24'
    env = dict(os.environ, TMPDIR=str(SUPPORT / 'tmp'), SDKROOT=str(sdk),
        IPHONEOS_DEPLOYMENT_TARGET='17.0', NMB_CORE_SOURCE=str(PATCH / 'FairladyMetalRuntime.rs'), NMB_PANIC_SOURCE=str(PATCH / 'panic-record.rs'),
        NMB_RUNTIME_ID=hashlib.sha256(json.dumps(pins, sort_keys=True).encode()).hexdigest()[:32],
        CC_aarch64_apple_ios=str(clang), AR_aarch64_apple_ios='/usr/bin/llvm-ar',
        CFLAGS_aarch64_apple_ios='-target arm64-apple-ios17.0 -isysroot ' + str(sdk))
    for key in ('NMB_FIXTURE_AIR', 'NMB_FC_AIR', 'NMB_SCANOUT_AIR'):
        env[key] = str(BASE / 'metal-bridge' / (key + '.air'))
    command = [shutil.which('cargo'), 'build', '--offline', '--locked', '--release',
        '--manifest-path', str(runtime / 'Cargo.toml'), '--target', 'aarch64-apple-ios',
        '--target-dir', str(target)]
    with (ANALYSIS / 'runtime-compile.log').open('wb') as output:
        subprocess.run(command, cwd=ROOT, env=env, stdout=output, stderr=subprocess.STDOUT, check=True)
    assert pins == {name: digest(ROOT / name) for name in pins}
    report = dict(real_arm64_rust_bridge_recompiled=True, full_dependency_source_tree_verified=True,
        original_sources_and_archive_unchanged=True, dependency_files=len(tree['files']),
        pinned_inputs=pins, source_sha256={str((BASE / 'metal2vulkan' / name).relative_to(ROOT)): expected
                                         for name, expected in tree['files'].items()},
        command=command, archive_sha256=digest(library), hardware_tested=False)
    report['source_sha256'].update(pins)
    for name in ('Cargo.toml', 'Cargo.lock'):
        path = runtime / name
        report['source_sha256'][str(path.relative_to(ROOT))] = digest(path)
    stamp.write_text(json.dumps(report, indent=2) + '\n')
    (ANALYSIS / 'runtime-build.json').write_text(json.dumps(report, indent=2) + '\n')
    return report

if __name__ == '__main__':
    main()
