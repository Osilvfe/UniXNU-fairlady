import json
from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run88-analysis'
UFS = DEVICE / 'out/linux-controller/drivers/NativeUfs'
SOURCE = DEVICE / 'out/run88-build/fairlady/ufs-source'


def run(name, arguments):
    with (ANALYSIS / f'{name}.log').open('wb') as stream:
        subprocess.run(arguments, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


run('store-test-compile', ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
    '-fsanitize=address,undefined', '-I', str(DEVICE / 'drivers/StoreProbe'),
    '-I', str(DEVICE / 'out/linux-controller/drivers/RamBlock'),
    str(DEVICE / 'drivers/StoreProbe/Test.cpp'), '-o', str(ANALYSIS / 'test-store')])
run('store-test', [str(ANALYSIS / 'test-store')])
with tempfile.TemporaryDirectory(prefix='run88-root-tests-') as directory:
    temporary = Path(directory)
    for name in ('RootLayout', 'RootWindowRead', 'RootDiagnostics', 'RootPublication'):
        text = (UFS / f'tests/{name}.cpp').read_text()
        text = text.replace('"../', '"' + str(SOURCE) + '/')
        text = text.replace('{0ULL,UINT64_MAX}', '{uint64_t(0),UINT64_MAX}')
        fixture = temporary / f'{name}.cpp'
        fixture.write_text(text)
        arguments = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
            '-Wno-unused-but-set-global', '-g', '-fsanitize=address,undefined',
            '-I', str(UFS / 'tests'), str(fixture), '-o', str(ANALYSIS / f'test-{name}')]
        if name == 'RootLayout':
            arguments += ['-lcrypto']
        run(name + '-compile', arguments)
        arguments = [str(ANALYSIS / f'test-{name}')]
        if name == 'RootLayout':
            arguments += [str(DEVICE.parent / 'out/dual_sys/unixnu-root-full.img')]
        run(name, arguments)

for name in ('console', 'wire-layout', 'user-trap', 'ui-exit', 'ui-fault', 'display-handoff',
             'crash-info', 'container-call', 'container-xpc', 'throw-stack', 'panic-layout'):
    executable = ANALYSIS / f'test-{name}'
    run(name + '-compile', ['clang', '-std=gnu17', '-g', '-fsanitize=address,undefined',
        '-I', str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
        str(DEVICE / f'drivers/BootProgress/Test/{name}.c'), '-o', str(executable)])
    run(name + '-test', [str(executable)])

for name, definitions in (
    ('legacy', []),
    ('activity', ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1', '-DXNU_FAIRLADY_LSD_ACTIVITY=1']),
    ('store', ['-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
               '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_STORE_PROBE=1'])):
    executable = ANALYSIS / f'test-hud-{name}'
    run('hud-' + name + '-compile', ['clang', '-std=gnu17', '-g', '-fsanitize=address,undefined',
        '-I', str(DEVICE / 'drivers/StoreProbe'),
        '-I', str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
        *definitions, str(DEVICE / 'drivers/BootProgress/Test/scanout-hud.c'), '-o', str(executable)])
    run('hud-' + name + '-test', [str(executable)])

for phase, kernel in (
    ('source', DEVICE / 'out/run88-build/fairlady/kernel/kernel.macho'),
    ('prelinked', DEVICE / 'out/run88-prelink/kernel.prelinked.macho')):
    run(phase + '-entry-alignment', ['python', 'drivers/BootProgress/Test/early-alignment.py',
        str(kernel), '--report', str(ANALYSIS / f'{phase}-entry-alignment.json')])
(ANALYSIS / 'tests-passed.json').write_text(json.dumps(dict(store=True, root=True, console=True,
    hud=True, physical_entry=True, hardware_tested=False), indent=2) + '\n')
