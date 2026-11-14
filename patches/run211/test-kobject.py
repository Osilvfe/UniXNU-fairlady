import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run211'
ANALYSIS = CURRENT / 'analysis'


def main():
    source = CURRENT / 'build/fairlady/osfmk/ipc_kobject.c'
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    production = source.read_text()
    dispatch = method(production, '\t\tif (kr == KERN_DENIED &&')
    with tempfile.TemporaryDirectory(prefix='kobject-original-', dir=ANALYSIS) as temporary:
        folder = Path(temporary)
        (folder / 'ipc_kobject.c').write_bytes(source.read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(folder.relative_to(ROOT)),
                        str(PATCH / 'native-kobject.patch')], cwd=ROOT, check=True)
        assert (folder / 'ipc_kobject.c').read_bytes() == (PATCH / 'reference/ipc_kobject.c').read_bytes()
    server = ROOT / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/device/device_server.h'
    text = server.read_text()
    structures = []
    for name in ('io_connect_map_memory_into_task', 'io_connect_unmap_memory_from_task'):
        for prefix in ('__Request__', '__RequestKData__', '__RequestUData__'):
            end = text.index('} ' + prefix + name + '_t') + len('} ' + prefix + name + '_t')
            start = text.rfind('typedef struct {', 0, end)
            structures.append(text[start:end] + ';')
    fixture = (PATCH / 'native-kobject-test.c').read_text()
    fixture = fixture.replace('@STRUCTS@', '\n'.join(structures)).replace('@DISPATCH@', dispatch)
    host_source = ANALYSIS / 'native-kobject-test.c'
    host_source.write_text(fixture)
    target = ANALYSIS / 'native-kobject-test'
    subprocess.run(['/usr/bin/clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(PATCH),
                    str(host_source), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'native-kobject-test.log').write_text(result.stdout + result.stderr)
    assert production.count('mac_task_kobj_msg_evaluate(curproc,') == 1
    assert production.index('mac_task_kobj_msg_evaluate(curproc,') < production.index('if (kr == KERN_DENIED &&')
    assert production.index('fairlady_gpu_native_kobject_gate(req_hdr, req_data)') < production.index('(*ptr->kroutine)(req_hdr, req_data')
    report = dict(asan_ubsan_passed=True, production_decoder_and_dispatch_tested=True,
        actual_generated_kernel_map_unmap_request_types_used=True,
        malformed_shape_descriptors_ndr_and_wrong_ports_rejected=True,
        retained_task_and_connection_references_balanced=True,
        original_callback_and_non_kern_denied_results_preserved=True,
        all_unrelated_kobject_source_byte_preserved=True, actual_ios_ipc_not_executed=True,
        source_sha256={str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                       for path in (source, server, PATCH / 'NativeKobjectGate.h', PATCH / 'native-kobject.patch')})
    (ANALYSIS / 'native-kobject-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
