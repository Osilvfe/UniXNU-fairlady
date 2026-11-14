import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
CURRENT = ROOT / 'out/current/run205'
ANALYSIS = CURRENT / 'analysis'
REFERENCE = ROOT.parent / 'UniXNU/kits/VerifiedRoot'


def main():
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
             '-I' + str(REFERENCE / 'include'), '-I' + str(PATCH)]
    objects = []
    for source in (REFERENCE / 'src/verified_root.c', REFERENCE / 'tests/openssl_provider.c'):
        target = ANALYSIS / (source.stem + '-host.o')
        subprocess.run(['/usr/bin/clang', '-std=c11', *flags, '-c', str(source), '-o', str(target)], check=True)
        objects.append(str(target))
    target = ANALYSIS / 'packed-policy-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', *flags, str(PATCH / 'policy-test.cpp'), *objects, '-lcrypto', '-o', str(target)], check=True)
    results = []
    for name in ('os', 'systemos'):
        original = ROOT / 'out/current/run92/build/fairlady/owner-policy' / name
        result = subprocess.run([str(target), str(original / 'manifest.bin'),
            str(CURRENT / 'build/fairlady/owner-policy' / (name + '.packed')), str(original / 'trusted-key.bin')],
            capture_output=True, text=True, check=True)
        (ANALYSIS / ('packed-policy-' + name + '.log')).write_text(result.stdout + result.stderr)
        print(name + ': ' + result.stdout, end='', flush=True)
        results.append(name)
    (ANALYSIS / 'packed-policy-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        original_rsa_signatures_and_full_canonical_hash_tables_verified=True,
        byte_for_byte_full_roundtrip_verified=results, malformed_and_corrupt_inputs_refused=True), indent=2) + '\n')


if __name__ == '__main__':
    main()

