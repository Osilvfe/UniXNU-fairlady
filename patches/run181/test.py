import hashlib
import json
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run181'
ANALYSIS = CURRENT / 'analysis'
PATCHES = Path(__file__).resolve().parent


def grant_tests(fixture):
    source = (CURRENT / 'build/fairlady/gpu/GpuProbeLaunch.c').read_text()
    (fixture / 'ProbeLaunch.inc').write_text(re.sub(r'^#include[^\n]*\n', '', source, flags=re.M))
    source = (DEVICE / 'patches/run180/probe-launch-test.cpp').read_text()
    source = source.replace('struct proc { char p_name[20]; int pid; };',
                            'struct proc { char p_name[20]; int pid; uint64_t p_textoff = 0; };')
    source = source.replace('static proc_t current_proc() { return &caller; }', '''static bool runningProbe;
static uint64_t identitySalt, currentFlags = CS_VALID | CS_SIGNED;
static bool haveText = true;
static proc_t current_proc() { return runningProbe ? &child : &caller; }
static uint64_t proc_uniqueid(proc_t value) { return uint64_t(reinterpret_cast<uintptr_t>(value)) + identitySalt; }
static uint64_t proc_getcsflags(proc_t) { return currentFlags; }
static vnode_t proc_getexecutablevnode(proc_t) { return haveText ? &executable : nullptr; }
static unsigned kauth_cred_get() { return context.uid; }''')
    marker = '    std::puts("probe launch:'
    assert source.count(marker) == 1
    source = source.replace(marker, '''    runningProbe = true;
    assert(fairlady_gpu_probe_authorized());
    context.uid = 501; assert(!fairlady_gpu_probe_authorized()); context.uid = 0;
    identitySalt++; assert(!fairlady_gpu_probe_authorized()); identitySalt--;
    child.pid++; assert(!fairlady_gpu_probe_authorized()); child.pid--;
    currentFlags &= ~CS_VALID; assert(!fairlady_gpu_probe_authorized()); currentFlags |= CS_VALID;
    currentFlags &= ~CS_SIGNED; assert(!fairlady_gpu_probe_authorized()); currentFlags |= CS_SIGNED;
    haveText = false; assert(!fairlady_gpu_probe_authorized()); haveText = true;
    executable.mount = 1; assert(!fairlady_gpu_probe_authorized()); executable.mount = 3;
    executable.attributes.va_uid = 501; assert(!fairlady_gpu_probe_authorized()); executable.attributes.va_uid = 0;
    executable.attributes.va_mode = 0777; assert(!fairlady_gpu_probe_authorized()); executable.attributes.va_mode = 0755;
    correctPath = false; assert(!fairlady_gpu_probe_authorized()); correctPath = true;
    correctHash = false; assert(!fairlady_gpu_probe_authorized()); correctHash = true;
    launchRecord = (uint64_t)2 << 32; assert(!fairlady_gpu_probe_authorized()); launchRecord = (uint64_t)4 << 32;
    native_owner_data_stage = 3; assert(!fairlady_gpu_probe_authorized()); native_owner_data_stage = 4;
    runningProbe = false; assert(!fairlady_gpu_probe_authorized()); runningProbe = true;
    const unsigned putsBefore = vnodePuts;
    assert(fairlady_gpu_probe_authorized() && vnodePuts == putsBefore + 1);
    uint32_t grantStage, grantError;
    fairlady_gpu_probe_grant_get(&grantStage, &grantError);
    assert(grantStage == 7 && !grantError);
''' + marker)
    target = fixture / 'probe-launch-test'
    (fixture / 'probe-launch-test.cpp').write_text(source)
    flags = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
             '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(fixture),
             '-I' + str(CURRENT / 'build/fairlady/gpu')]
    subprocess.run(flags + [str(fixture / 'probe-launch-test.cpp'), '-lcrypto', '-o', str(target)], check=True)
    subprocess.run([str(target)], check=True)
    iokit = (CURRENT / 'build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()
    helper = iokit[iokit.index('static bool\nfairlady_gpu_open_grant('):iokit.index('kern_return_t\nis_io_service_open_extended(')]
    source = (PATCHES / 'open-gate-test.cpp').read_text().replace('@GRANT@', helper)
    (fixture / 'open-gate-test.cpp').write_text(source)
    target = fixture / 'open-gate-test'
    subprocess.run(flags + [str(fixture / 'open-gate-test.cpp'), '-o', str(target)], check=True)
    subprocess.run([str(target)], check=True)
    assert iokit.count('!fairladyGpuGrant && !native_sandbox_grant(service)') == 3
    before = (DEVICE / 'out/current/run93/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()
    assert iokit[:iokit.index('extern "C" int fairlady_gpu_probe_authorized(void);')] == before[:before.index('kern_return_t\nis_io_service_open_extended(')]
    gpu_user = (CURRENT / 'build/fairlady/gpu/GpuUser.cpp').read_text()
    assert 'task != current_task() || type || !fairlady_gpu_probe_authorized()' in gpu_user
    print('GPU grant: exact class/task/type and signed root identity negative cases passed', flush=True)


def main():
    fixture = ANALYSIS / 'panic-fixture'
    fixture.mkdir(parents=True, exist_ok=True)
    console = CURRENT / 'build/fairlady/boot-progress/BootProgress.c'
    original = DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c'
    assert console.read_bytes() == original.read_bytes().replace(b'RUN178', b'RUN181')
    renderer = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text()
    renderer = renderer.replace('#include "../BootProgress.c"', '#include "' + str(console) + '"')
    (fixture / 'console.c').write_text(renderer)
    decoder = (DEVICE / 'drivers/BootProgress/Test/panic-layout.c').read_text()
    decoder = decoder[decoder.index('static void read_screen('):decoder.index('static void write_frame(')]
    source = (DEVICE / 'patches/run113/panic-first.c').read_text()
    source = source.replace('@DECODE@', decoder).replace('RUN113', 'RUN181')
    source += '\nvoid fairlady_gpu_start(void) {}\n'
    source += 'void fairlady_gpu_status_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "GPU ready"); }\n'
    (fixture / 'panic-first.c').write_text(source)
    target = ANALYSIS / 'panic-first-test'
    arguments = ['/usr/bin/clang', '-std=gnu17', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
        '-I' + str(DEVICE / 'drivers/BootProgress'),
        '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver')]
    for name in ('MATCHED_21H461', 'EARLY_HUD', 'UI_ROLE_PROBE', 'LSD_TRACE', 'LSD_ACTIVITY',
                 'LSD_LONGRUN', 'UI_DISPLAY_CHAIN', 'SWAP_PATH'):
        arguments.append('-DXNU_FAIRLADY_' + name + '=1')
    arguments += [str(fixture / 'panic-first.c'), '-o', str(target)]
    subprocess.run(arguments, check=True)
    result = subprocess.run([str(target)], check=True, capture_output=True, text=True)
    grant_tests(fixture)
    report = dict(actual_console_source_tested=True, asan_ubsan_passed=True,
        run178_byte_identical_except_banner=True,
        preformat_visibility_and_complete_idempotent_repaint=True,
        console_sha256=hashlib.sha256(console.read_bytes()).hexdigest(),
        gpu_grant_negative_tests_passed=True,
        command=arguments, stdout=result.stdout, stderr=result.stderr, hardware_tested=False)
    (ANALYSIS / 'panic-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
