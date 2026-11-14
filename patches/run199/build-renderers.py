import argparse
import ast
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile


ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
SUPPORT = ROOT / 'out/build-support/run199'
UPSTREAM = PATCH / 'reference/upstream'
SDK = SUPPORT / 'ios-sdks/iPhoneOS16.5.sdk'
CLANG = ROOT / 'out/linux-toolchain/llvm/bin/clang-24'
ENV = dict(os.environ, TMPDIR=str(SUPPORT / 'tmp'), SDKROOT=str(SDK),
           IPHONEOS_DEPLOYMENT_TARGET='17.0', HTTPS_PROXY='http://127.0.0.1:7890',
           HTTP_PROXY='http://127.0.0.1:7890')


def run(arguments, **options):
    subprocess.run([str(argument) for argument in arguments], env=ENV, check=True, **options)


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def source(name, archive, patches):
    target = SUPPORT / name
    identity = {'archive_sha256': digest(archive),
                'patches': {str(path.relative_to(PATCH)): digest(path) for path in patches}}
    stamp = SUPPORT / (name + '-source.json')
    if stamp.exists():
        previous = json.loads(stamp.read_text())
        assert all(previous[key] == value for key, value in identity.items())
        assert all(digest(target / name) == value for name, value in previous['files'].items())
        return target
    if target.exists():
        assert not any(target.iterdir()), 'Refuse an unidentified source tree'
    target.mkdir(exist_ok=True)
    with tarfile.open(archive) as stream:
        prefix = stream.getmembers()[0].name.split('/')[0] + '/' if name == 'metal2vulkan' else ''
        for member in stream.getmembers():
            if prefix:
                member.name = member.name.removeprefix(prefix)
            if member.name:
                stream.extract(member, target, filter='data')
    for path in patches:
        run(['patch', '-p1', '--fuzz=0', '--forward', '--batch', '-d', target, '-i', path])
    identity['files'] = {str(path.relative_to(target)): digest(path)
                         for path in sorted(target.rglob('*')) if path.is_file()}
    stamp.write_text(json.dumps(identity, indent=2) + '\n')
    return target


def mesa():
    pins = json.loads((UPSTREAM / 'core/scripts/data/adreno-compiler-inputs.json').read_text())
    patches = [UPSTREAM / 'core' / name for name in pins['patches']] + [PATCH / 'mesa-fairlady-chip.patch']
    target = source('mesa', ROOT / 'out/reference/mesa-85fda3b/source.tar.gz', patches)
    output = SUPPORT / 'turnip-ios'
    flags = ['-target', 'arm64-apple-ios17.0', '-isysroot', str(SDK), '-fstack-protector-strong']
    link_flags = flags + ['--ld-path=/usr/bin/ld64.lld', '-Wl,-platform_version,ios,17.0,16.5']
    cross = SUPPORT / 'ios.cross'
    cross.write_text('[binaries]\n' + '\n'.join(
        key + ' = ' + repr(value) for key, value in {
            'c': [str(CLANG), '-target', 'arm64-apple-ios17.0'],
            'cpp': [str(CLANG.parent / 'clang++'), '-target', 'arm64-apple-ios17.0'],
            'objc': [str(CLANG), '-target', 'arm64-apple-ios17.0'],
            'ar': '/usr/bin/llvm-ar', 'strip': '/usr/bin/llvm-strip',
            'pkg-config': '/usr/bin/false'}.items()) +
        '\n[host_machine]\nsystem = \'darwin\'\ncpu_family = \'aarch64\'\ncpu = \'arm64\'\nendian = \'little\'\n'
        '[properties]\nneeds_exe_wrapper = true\n[built-in options]\n' +
        '\n'.join(key + ' = ' + repr(link_flags if 'link' in key else flags) for key in (
            'c_args', 'cpp_args', 'objc_args', 'c_link_args', 'cpp_link_args', 'objc_link_args')) + '\n')
    options = ['-Dgallium-drivers=', '-Dvulkan-drivers=freedreno', '-Dfreedreno-kmds=darwin',
               '-Dtu-darwin-abi-dir=' + str(UPSTREAM / 'native-adreno'), '-Dplatforms=',
               '-Dglx=disabled', '-Degl=disabled', '-Dgbm=disabled', '-Dopengl=false',
               '-Dgles1=disabled', '-Dgles2=disabled', '-Dllvm=disabled', '-Dshared-glapi=disabled',
               '-Dxmlconfig=disabled', '-Dshader-cache=disabled', '-Dtools=', '-Dbuild-tests=false',
               '-Dvideo-codecs=', '-Dvulkan-layers=', '-Dlibunwind=disabled', '-Dlmsensors=disabled',
               '-Dvalgrind=disabled', '-Dexpat=disabled', '-Dzstd=disabled',
               '-Dbuildtype=release', '-Db_ndebug=true', '-Dcpp_rtti=false']
    if not (output / 'build.ninja').exists():
        run(['meson', 'setup', output, target, '--cross-file', cross, '--wrap-mode=nodownload', *options])
    run(['ninja', '-C', output, '-j8', 'src/freedreno/vulkan/libvulkan_freedreno.dylib'])


def bridge():
    text = (UPSTREAM / 'core/scripts/build-adreno-metal-bridge.py').read_text()
    names = ast.literal_eval('[' + re.search(r"PATCHES = .*?name in \[(.*?)\]\]", text, re.S)[1] + ']')
    patches = [UPSTREAM / 'adreno-metal/bridge/patches' / name for name in names]
    target = source('metal2vulkan', ROOT / 'out/reference/metal2vulkan-963f0e6.tar.gz', patches)
    output = SUPPORT / 'metal-bridge'
    output.mkdir(exist_ok=True)
    runtime = UPSTREAM / 'adreno-metal/bridge/NativeMetalBridge.rs'
    original = runtime.read_text()
    objects = '#[path = "NativeMetalObjects.rs"]\npub mod objects;'
    assert original.count(objects) == 1
    minimal = '\n'.join(line for line in original.replace(objects, '').splitlines() if not line.startswith('//!')) + '\n'
    generated = output / 'FairladyMetalRuntime.rs'
    generated.write_text(minimal)
    (output / 'runtime-subset.json').write_text(json.dumps(dict(original_sha256=digest(runtime),
        generated_sha256=digest(generated), excluded_module='NativeMetalObjects.rs',
        purpose='selftest runtime only; no system Metal frontend is packaged'), indent=2) + '\n')
    ENV['NMB_CORE_SOURCE'] = str(generated)
    fixtures = {
        'NMB_FIXTURE_AIR': target / 'crates/metal2vulkan-validation/fixtures/public/examples/runtime_examples.ll',
        'NMB_FC_AIR': target / 'crates/metal2vulkan-validation/fixtures/public/kernel_function_constant_gate_fold.ll',
        'NMB_SCANOUT_AIR': UPSTREAM / 'adreno-metal/shaders/scanout_convert.ll'}
    for key, path in fixtures.items():
        result = output / (key + '.air')
        if not result.exists():
            run(['/usr/bin/llvm-as', path, '-o', result])
        ENV[key] = str(result)
    ENV['NMB_RUNTIME_ID'] = digest(SUPPORT / 'metal2vulkan-source.json')[:32]
    manifest = output / 'Cargo.toml'
    manifest.write_text('[package]\nname = "fairlady-metal-bridge"\nversion = "0.1.0"\nedition = "2024"\n'
        '[workspace]\n[lib]\ncrate-type = ["staticlib"]\npath = ' +
        json.dumps(str(PATCH / 'metal-bridge.rs')) + '\n[dependencies]\n' +
        'metal2vulkan = {path = ' + json.dumps(str(target / 'crates/metal2vulkan')) + ', features = ["ash"]}\n' +
        'metal2vulkan-runtime = {path = ' + json.dumps(str(target / 'crates/metal2vulkan-runtime')) + '}\n' +
        'libc = "0.2"\nsha2 = {version = "0.10", features = ["asm"]}\n' +
        '[profile.release]\npanic = "unwind"\ndebug = 1\ncodegen-units = 1\nlto = "fat"\nopt-level = "s"\n')
    ENV['CC_aarch64_apple_ios'] = str(CLANG)
    ENV['AR_aarch64_apple_ios'] = '/usr/bin/llvm-ar'
    ENV['CFLAGS_aarch64_apple_ios'] = '-target arm64-apple-ios17.0 -isysroot ' + str(SDK)
    run(['cargo', 'build', '--release', '--manifest-path', manifest, '--target', 'aarch64-apple-ios',
         '--target-dir', SUPPORT / 'cargo-target'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('component', choices=['turnip', 'metal'])
    options = parser.parse_args()
    (SUPPORT / 'tmp').mkdir(parents=True, exist_ok=True)
    assert SDK.is_dir()
    {'turnip': mesa, 'metal': bridge}[options.component]()
