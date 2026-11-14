import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run219'
ANALYSIS = CURRENT / 'analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    native = (PATCH / 'GpuNativeClient.inc').read_text()
    iokit = CURRENT / 'build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp'
    previous = ROOT / 'out/current/run203/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp'
    with tempfile.TemporaryDirectory(prefix='map-original-', dir=ANALYSIS) as temporary:
        path = Path(temporary)
        (path / 'IOUserClient.cpp').write_bytes(iokit.read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(ROOT)),
                        str(PATCH / 'native-cpu-map.patch')], cwd=ROOT, check=True)
        assert (path / 'IOUserClient.cpp').read_bytes() == previous.read_bytes()
    text = (PATCH / 'native-memory-test.cpp').read_text()
    sections = {
        '@BO@': native[native.index('struct NativeBo {'):native.index('struct NativeSession {')],
        '@CREATE@': method(native, '    IOReturn create('),
        '@DESTROY@': method(native, '    IOReturn destroy('),
        '@DESCRIBE@': method(native, '    bool describe('),
        '@POLICY@': method(native, '    IOReturn cpuMapPolicy('),
        '@MESSAGE@': method(native, '    bool cpuMessagePolicy('),
        '@KOBJECT@': method(native, 'extern "C" int fairlady_gpu_native_kobject_grant('),
        '@VIEW@': method(native, '    IOReturn clientMemoryForType('),
        '@GATE@': method(native, 'extern "C" IOReturn fairlady_gpu_native_cpu_map_policy('),
        '@OBSERVER@': method(native, 'extern "C" void fairlady_gpu_native_cpu_map_observed('),
        '@MAP@': method(iokit.read_text(), 'IOMemoryMap *\nIOUserClient::mapClientMemory64(')}
    for marker, contents in sections.items():
        assert text.count(marker) == 1
        text = text.replace(marker, contents)
    source = ANALYSIS / 'native-memory-test.cpp'
    source.write_text(text)
    target = ANALYSIS / 'native-memory-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(source), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'native-memory-test.log').write_text(result.stdout + result.stderr)
    hook = method(iokit.read_text(), 'is_io_connect_map_memory_into_task\n(')
    assert hook.count('fairlady_gpu_native_cpu_map_policy(client, into_task, flags, *address)') == 1
    assert 'map = err ? nullptr : client->mapClientMemory64( memory_type, into_task, flags, *address );' in hook
    assert hook.count('fairlady_gpu_native_cpu_map_observed(client, err);') == 1
    report = dict(asan_ubsan_passed=True, production_allocator_describe_destroy_and_client_methods_tested=True,
        original_iokit_map_client_memory_function_executed=True,
        named_pageable_wc_descriptor_pinned_before_shared_cpu_and_gpu_views=True,
        scattered_257_page_owned_bo_and_private_arena_and_import_tested=True,
        private_arena_inaccessible_to_user_view=True, exact_owner_target_and_wc_mapping_flags_checked=True,
        allocation_prepare_map_short_span_and_complete_faults_tested=True,
        leases_and_unknown_gpu_unmap_preserve_backing=True, actual_map_transport_result_recorded=True,
        unrelated_iokit_source_byte_preserved=True, ios_vm_and_hardware_not_executed=True,
        tested_source_sha256={str((PATCH / name).relative_to(ROOT)):
            hashlib.sha256((PATCH / name).read_bytes()).hexdigest() for name in ('GpuNativeClient.inc', 'GpuNative.h', 'native-cpu-map.patch')})
    (ANALYSIS / 'native-memory-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
