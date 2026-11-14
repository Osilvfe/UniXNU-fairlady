import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run99'


def main():
    previous = DEVICE / 'patches/run98/test.py'
    source = previous.read_text().replace('out/current/run98', 'out/current/run99').replace('RUN98', 'RUN99')
    namespace = {'__file__': str(previous), '__name__': 'run98_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    subprocess.run(['python', 'scripts/test-adt.py'], cwd=DEVICE, check=True)
    original = DEVICE / 'out/build-support/feeds/xnu-0b4b910d/iokit/Kernel/IOPlatformExpert.cpp'
    text = original.read_text()
    start = text.index('void\nIOPlatformExpertDevice::generatePlatformUUID( void )')
    end = text.index('\n/* * *', start)
    function = text[start:end]
    identity = runpy.run_path(str(DEVICE / 'patches/run99/identity.py'))
    expected = identity['platform_uuid'](identity['CHIP_ID'], identity['IDENTITY_SEED'])
    fixture = Path(__file__).with_name('platform-uuid-test.cpp').read_text()
    fixture = fixture.replace('@PLATFORM_UUID_FUNCTION@', function).replace('@EXPECTED_UUID@', expected)
    with tempfile.TemporaryDirectory(prefix='fairlady-run99-uuid-') as temporary:
        source = Path(temporary) / 'uuid.cpp'
        source.write_text(fixture)
        executable = source.with_suffix('')
        subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-deprecated-declarations', '-fsanitize=address,undefined',
                        str(source), '-lcrypto', '-luuid', '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    report = json.loads((CURRENT / 'analysis/host-tests.json').read_text())
    report.update(native_platform_uuid_source_exercised=True, native_uuid_valid_and_missing_length_cases=True,
                  native_uuid_source_sha256=hashlib.sha256(function.encode()).hexdigest(),
                  expected_native_platform_uuid=expected, adt_cli_identity_forwarding_tested=True)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: actual native ARM UUID source branch, exact field lengths, stable development seed and ADT CLI forwarding')


if __name__ == '__main__':
    main()
