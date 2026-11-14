import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run206/analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    source = ANALYSIS / 'library-check-test.c'
    source.write_text('''#include "MetalLibraryCheck.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    assert(argc == 4);
    unsigned char digest[32];
    for (unsigned index = 0; index < 32; index++) {
        unsigned word;
        assert(sscanf(argv[3] + index * 2, "%2x", &word) == 1);
        digest[index] = (unsigned char)word;
    }
    char message[96] = {0};
    const int result = fairlady_metal_library_check(argv[1], strtoull(argv[2], 0, 10), digest, message);
    puts(message);
    return result;
}
''')
    target = ANALYSIS / 'library-check-test'
    subprocess.run(['/usr/bin/clang', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-Wno-deprecated-declarations', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-DFAIRLADY_METAL_LIBRARY_HOST=1', '-I' + str(PATCH), str(PATCH / 'metal-library.c'), str(source),
        '-lcrypto', '-o', str(target)], check=True)
    cases = []
    def check(path, data, prefix):
        result = subprocess.run([str(target), str(path), str(len(data)), hashlib.sha256(data).hexdigest()], capture_output=True, text=True)
        assert result.returncode == (1 if prefix else 0), result.stdout + result.stderr
        assert result.stdout.startswith(prefix), result.stdout
        cases.append(dict(case=path.name, result=result.stdout.strip()))
    with tempfile.TemporaryDirectory(prefix='library-', dir=ANALYSIS) as folder:
        base = Path(folder)
        data = struct.pack('<4I', 0xfeedfacf, 0x100000c, 0, 6) + bytes(17000)
        path = base / 'good'; path.write_bytes(data); path.chmod(0o755); check(path, data, '')
        check(base / 'missing', data, 'LIB open e=')
        path = base / 'short'; path.write_bytes(data[:-1]); path.chmod(0o755); check(path, data, 'LIB size=')
        path = base / 'corrupt'; path.write_bytes(data[:-1] + b'x'); path.chmod(0o755); check(path, data, 'LIB hash mismatch')
        path = base / 'mode'; path.write_bytes(data); path.chmod(0o600); check(path, data, 'LIB identity')
        path = base / 'symlink'; path.symlink_to(base / 'good'); check(path, data, 'LIB open e=')
        altered = bytearray(data); struct.pack_into('<I', altered, 4, 0x1000007)
        path = base / 'wrong-cpu'; path.write_bytes(altered); path.chmod(0o755); check(path, altered, 'LIB format')
    library = ROOT / 'out/current/run206/user/libvulkan_freedreno.dylib'
    if not library.exists(): library = ROOT / 'out/current/run201/user/libvulkan_freedreno.dylib'
    with tempfile.TemporaryDirectory(prefix='target-library-', dir=ANALYSIS) as folder:
        installed = Path(folder) / library.name
        installed.write_bytes(library.read_bytes())
        installed.chmod(0o755)
        check(installed, library.read_bytes(), '')
    (ANALYSIS / 'library-check-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        production_library_check_source_tested=True, host_uses_openssl_hash_backend=True,
        real_signed_target_library_bytes_checked=True, cases=cases, ios_dyld_not_executed=True), indent=2) + '\n')
    print('PASS: library no-follow open, exact signed bytes/hash, size/mode/CPU rejection, multichunk read and actual target dylib', flush=True)


if __name__ == '__main__':
    main()

