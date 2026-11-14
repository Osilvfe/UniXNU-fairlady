#!/usr/bin/env python3
"""Build the upstream RAM transport and audit its original-storage ABI."""
import hashlib
import json
from pathlib import Path
import runpy
import subprocess


def main():
    root = Path(__file__).resolve().parents[1]
    subprocess.run(['python3', str(root / 'scripts/build-arm-driver.py'), 'RamBlock'], check=True)
    functions = runpy.run_path(str(root / 'scripts/build-arm-platform.py'))
    output = root / 'build/ram-block'
    object_path = output / 'NativeRamBlock.o'
    manifest = json.loads((root / 'scripts/native-ufs-storage-abi.json').read_text())
    reference = root / 'build/native-ufs/IOBlockStorageDevice-reference.o'
    methods = functions['vtable_methods'](reference, '__ZTV20IOBlockStorageDevice', 190)
    actual = functions['vtable_methods'](object_path, '__ZTV14NativeRamBlock', 190)
    assert methods.count('___cxa_pure_virtual') == manifest['pure_virtual_slots'] == 14
    names = list(dict.fromkeys(methods + actual))
    readable = dict(zip(names, subprocess.check_output(['xcrun', 'c++filt'],
                        input='\n'.join(name[1:] for name in names) + '\n', text=True).splitlines()))
    overrides = 0
    for index, (expected, compiled) in enumerate(zip(methods, actual)):
        own = compiled.startswith(('__ZN14NativeRamBlock', '__ZNK14NativeRamBlock'))
        if expected == '___cxa_pure_virtual':
            assert own, (index, expected, compiled)
        elif compiled != expected:
            assert own and (index in (0, 1) or readable[compiled].split('::', 1)[1] == readable[expected].split('::', 1)[1])
        overrides += own
    _, symbols, _ = functions['macho_symbols'](object_path)
    undefined = sorted(name for name, _, kind in symbols if kind == 1 and 'IOBlockStorageDevice' in name)
    assert set(undefined) == set(manifest['bindings'])
    assert not any('IOBlockStorageDeviceD0Ev' in name or 'IOBlockStorageDeviceD1Ev' in name for name in undefined)
    binding_object = root / 'build/native-ufs/original-storage-bindings.o'
    assert binding_object.is_file()
    archive = output / 'libRamBlock.a'
    archive.unlink(missing_ok=True)
    subprocess.run(['xcrun', 'ar', 'rcs', archive, object_path], check=True)
    report = dict(component='RamBlock', virtual_methods_checked=190, concrete_overrides=overrides,
                  compiled_object_sha256=hashlib.sha256(object_path.read_bytes()).hexdigest(),
                  reference_object_sha256=hashlib.sha256(reference.read_bytes()).hexdigest(),
                  reference_object_linked=False, bindings=manifest['bindings'],
                  original_kernelcache_sha256=manifest['original_kernelcache_sha256'],
                  prelink_slide=manifest['prelink_slide'], storage_bindings_shared_with_native_ufs=True,
                  duplicate_binding_object_linked=False,
                  actual_io_qualified=False, hardware_tested=False)
    (output / 'bindings.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
