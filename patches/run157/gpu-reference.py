import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
REFERENCE = DEVICE / 'out/reference/nativeadreno-myron-a8xx'
REVISION = '5bbeb3b8d049a637a595090319835a49e58a8b56'
ANALYSIS = DEVICE / 'out/current/run157/analysis'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    assert subprocess.check_output(['git', '-C', str(REFERENCE), 'rev-parse', 'HEAD'], text=True).strip() == REVISION
    assert not subprocess.check_output(['git', '-C', str(REFERENCE), 'status', '--porcelain'], text=True).strip()
    components = ('Ring', 'CpInit', 'Irq', 'Timer')
    paths = [REFERENCE / name for name in ('README.md', 'LICENSE', 'NativeAdrenoChip.h',
        'NativeAdrenoService.cpp', 'NativeAdrenoFirmwareDefaults.cpp', 'NativeAdrenoABI.h',
        'NativeAdrenoSubmit.cpp', 'NativeAdrenoSubmit.h', 'NativeAdrenoPwrup.h',
        'NativeAdrenoPwrup.cpp', 'NativeAdrenoPwrupRegs.h', 'tests/XnuMemoryFixture.h')]
    paths += [REFERENCE / ('NativeAdreno' + name + suffix) for name in components for suffix in ('.h', '.cpp')]
    paths += [REFERENCE / ('tests/test_' + name + '.cpp') for name in ('ring', 'cpinit', 'irq', 'timer')]
    hashes = {str(path.relative_to(REFERENCE)): digest(path) for path in paths}
    evidence = ANALYSIS / 'upstream/nativeadreno-myron-a8xx'
    for path in paths:
        destination = evidence / path.relative_to(REFERENCE)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, destination)
    pm4 = DEVICE / 'out/linux-controller/kits/AdrenoPM4'
    for name in ('AdrenoPM4.c', 'AdrenoPM4.h', 'LICENSE'):
        destination = evidence / 'AdrenoPM4' / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(pm4 / name, destination)
    fixture = REFERENCE / 'tests/XnuMemoryFixture.h'
    tested = []
    with tempfile.TemporaryDirectory(prefix='fairlady-a8xx-reference-') as temporary:
        directory = Path(temporary)
        (directory / 'IOKit').mkdir()
        for name in ('IOTypes.h', 'IOLib.h'):
            (directory / 'IOKit' / name).write_text('')
        flags = ['-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-g']
        object_file = directory / 'AdrenoPM4.o'
        subprocess.run(['clang', '-std=c11', *flags, '-c', str(pm4 / 'AdrenoPM4.c'), '-o', str(object_file)], check=True)
        for name, sources in (
                ('ring', ['NativeAdrenoRing.cpp']),
                ('cpinit', ['NativeAdrenoCpInit.cpp', 'NativeAdrenoRing.cpp']),
                ('irq', ['NativeAdrenoIrq.cpp']),
                ('timer', ['NativeAdrenoTimer.cpp'])):
            binary = directory / name
            arguments = ['clang++', '-std=c++17', *flags, '-include', str(fixture),
                '-I' + str(directory), '-I' + str(REFERENCE), '-I' + str(pm4),
                str(REFERENCE / ('tests/test_' + name + '.cpp')),
                *(str(REFERENCE / source) for source in sources), str(object_file), '-o', str(binary)]
            subprocess.run(arguments, check=True)
            subprocess.run([str(binary)], check=True)
            tested.append(name)
    assert hashes == {str(path.relative_to(REFERENCE)): digest(path) for path in paths}
    report = dict(canoe_taycan_pll_implementation_reused=False,
        a740_powerup_not_forced_on_a840=True,
        repository='https://github.com/zg7681/NativeAdreno-myron', branch='a8xx', revision=REVISION,
        source_sha256=hashes, pm4_controller_revision=subprocess.check_output(
            ['git', '-C', str(DEVICE / 'out/linux-controller'), 'rev-parse', 'HEAD'], text=True).strip(),
        pm4_sha256={name: digest(pm4 / name) for name in ('AdrenoPM4.c', 'AdrenoPM4.h', 'LICENSE')},
        tested_components=tested, a8xx_software_register_peer_tests_passed=True, asan_ubsan=True,
        reusable=['A8xx register profile', 'ring and fence', 'CP initialization', 'interrupt decode',
                  'CP timer', 'Turnip BR/BOTH continuation policy'],
        requires_fairlady_adaptation=['Gen8.2.1 power and clocks', 'validated gen80200 GMU/SQE/AQE/ZAP firmware',
            'dedicated GPU/GMU SMMU contexts', 'XNU/native17 user-space and presentation integration'],
        submit_policy_reviewed_not_tested_here=True, kernel_integration_tested=False,
        gpu_mmio_accesses=False, gpu_acceleration_enabled=False, phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'gpu-reference-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
