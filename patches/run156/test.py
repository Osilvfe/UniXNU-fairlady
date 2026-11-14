import json
import re
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run156'


def main():
    runpy.run_path(str(PATCHES / 'sqe-test.py'))['main']()
    runpy.run_path(str(PATCHES / 'bus-test.py'))['main']()
    (CURRENT / 'analysis/host-tests.json').unlink(missing_ok=True)
    runpy.run_path(str(PATCHES / 'bootstrap-va-test.py'))['main']()
    runpy.run_path(str(PATCHES / 'gpu-context-test.py'))['main']()
    runpy.run_path(str(PATCHES / 'ap-ring-test.py'))['main']()
    adapter = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['main']()
    assert adapter['asan_ubsan_passed']
    runpy.run_path(str(PATCHES / 'gpu-ucode-test.py'))['main']()
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    with tempfile.TemporaryDirectory(prefix='fairlady-run156-') as temporary:
        directory = Path(temporary)
        flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES),
                 '-I' + str(DEVICE / 'patches/run107')]
        execute(directory, 'platform', (PATCHES / 'platform-test.cpp').read_text(), flags, 'clang++')
        execute(directory, 'hfi-protocol', (PATCHES / 'hfi-protocol-test.cpp').read_text(), flags, 'clang++')
        execute(directory, 'hfi-boot', (PATCHES / 'hfi-boot-test.cpp').read_text(), flags, 'clang++')
        execute(directory, 'hfi-start', (PATCHES / 'hfi-start-test.cpp').read_text(),
                flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        execute(directory, 'hfi-aqe', (PATCHES / 'hfi-aqe-test.cpp').read_text(),
                flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        execute(directory, 'hfi-aqe-off', (PATCHES / 'hfi-aqe-off-test.cpp').read_text(),
                flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        execute(directory, 'hfi-csw', (PATCHES / 'hfi-csw-test.cpp').read_text(),
                flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        execute(directory, 'hfi-fault', (PATCHES / 'hfi-fault-test.cpp').read_text(),
                flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        pm4 = DEVICE.parent / 'NativeAdreno-fairlady/kits/AdrenoPM4'
        subprocess.run(['clang', '-g', '-fsanitize=address,undefined', '-std=c11', '-c',
            str(pm4 / 'AdrenoPM4.c'), '-o', str(directory / 'pm4.o')], check=True)
        execute(directory, 'gpu-aperture', (PATCHES / 'gpu-aperture-test.cpp').read_text(),
            flags + ['-g', '-fsanitize=address,undefined'], 'clang++')
        execute(directory, 'gpu-exec', (PATCHES / 'gpu-exec-test.cpp').read_text(),
            flags + ['-g', '-fsanitize=address,undefined', '-I' + str(pm4), str(directory / 'pm4.o')], 'clang++')
        zap_binary = directory / 'gpu-zap'
        subprocess.run(['clang++', '-g', '-fsanitize=address,undefined', '-std=c++17',
            '-Wall', '-Wextra', '-Werror', str(PATCHES / 'gpu-zap-test.cpp'), '-o', str(zap_binary)], check=True)
        subprocess.run([str(zap_binary), str(DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_zap.mbn')], check=True)
        execute(directory, 'hfi-ack', (PATCHES / 'hfi-ack-test.cpp').read_text(), flags, 'clang++')
        old_table_boot = (DEVICE / 'patches/run138/hfi-boot-test.cpp').read_text().split('int main()', 1)[0]
        old_table_boot = old_table_boot.replace('#include "GmuBootSeq.h"',
            '#include "' + str(DEVICE / 'patches/run138/GmuBootSeq.h') + '"')
        old_table_boot = old_table_boot.replace('((malformed ? 65U : 4U) << 8)', '((malformed ? 65U : 3U) << 8)')
        old_table_boot += '''
int main() {
    Port model;
    FairladyGmuBootReport report;
    assert(gmuBootSequence(model, input(), &report) == 81);
    assert(report.phase == 6 && report.fwResult == 0x100 && report.hfiStatus == 1);
    assert(!report.ack && report.value == 0x1030f && report.reset == 1);
    assert(!report.replyData && !report.replyStatus && model.resets == 1);
    puts("PASS: exact photographed Run138 generic3 ACK falsely rejected by version-only four-word gate");
}
'''
        execute(directory, 'run138-generic-ack-refusal', old_table_boot, flags, 'clang++')
        legacy_boot = (PATCHES / 'gmu-boot-test.cpp').read_text().replace('#include "GmuBootSeq.h"',
            '#include "' + str(DEVICE / 'patches/run137/GmuBootSeq.h') + '"')
        legacy_boot = legacy_boot.replace('int main()\n{', '''int main()
{
    Port photographed; photographed.payload = 0xffffffffU; photographed.status = 8;
    FairladyGmuBootReport photographedReport;
    assert(gmuBootSequence(photographed, input(), &photographedReport) == 83);
    assert(photographedReport.phase == 6 && photographedReport.ack == 1 && photographedReport.value == 0x1040c);
    assert(photographedReport.replyData == 0xffffffffU && photographedReport.replyStatus == 8 && photographedReport.reset == 1);
''')
        execute(directory, 'run137-no-entry', legacy_boot, flags, 'clang++')
        allocator = (PATCHES / 'GmuMemory.cpp').read_text().split('static uint8_t *allocate(', 1)[1].split('static void publish(', 1)[0]
        allocator = 'static uint8_t *allocate(' + allocator.replace('bzero(', 'checkedBzero(')
        nc_memory = (PATCHES / 'nc-memory-test.cpp').read_text().replace('@ALLOCATE@', allocator)
        execute(directory, 'nc-memory', nc_memory, flags, 'clang++')
        old_boot = (PATCHES / 'gmu-boot-test.cpp').read_text().split('int main()', 1)[0]
        old_boot = old_boot.replace('#include "GmuBootSeq.h"',
            '#include "' + str(DEVICE / 'patches/run134/GmuBootSeq.h') + '"')
        old_boot += '''
int main() {
    Port model;
    FairladyGmuBootReport report;
    assert(gmuBootSequence(model, input(), &report) == 74);
    assert(report.phase == 2 && report.address == 0x3d8ec18 && report.value == 0x7f);
    assert(report.reset == 1 && !report.released && !model.starts && !model.doorbells);
    assert(model.writes.size() == 2 && model.registers[gmuBootToHostMask] == 0xffffffffU);
    puts("PASS: Run134 exact photographed AO7f readback falsely rejected before CM3 release");
}
'''
        execute(directory, 'run134-ao-mask-reproducer', old_boot, flags, 'clang++')
        execute(directory, 'gpu-power', (PATCHES / 'gpu-power-test.cpp').read_text(),
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
        execute(directory, 'gmu-clock', (PATCHES / 'gmu-clock-test.cpp').read_text(), flags, 'clang++')


        old_pll = (PATCHES / 'gmu-clock-test.cpp').read_text().split('int main()', 1)[0]
        old_pll = old_pll.replace('#include "GmuClockSeq.h"',
            '#include "' + str(DEVICE / 'patches/run131/GmuClockSeq.h') + '"')
        old_pll += '''
int main() {
    Port model;
    model.global[0] = 0xe0000005; model.global[4] = 0;
    model.global[0x18] = 0x0200040b; model.global[0x52020] = 0x10;
    FairladyGmuClockReport report;
    assert(gmuClockSequence(model, rails(), &report) == 57);
    assert(report.phase == 4 && report.offset == 0x3d90010 && report.sample == 0x00440031);
    assert(report.parentMHz == 600 && report.globalMode == 0xe0000005 && report.globalOp == 0);
    assert(report.globalUser == 0x0200040b && report.globalVote == 0x11 && report.reset == 1);
    assert(!model.starts && model.registers[0x14] == 0);
    Port existing; existing.registers[0x10] = 0x00440031;
    assert(gmuClockSequence(existing, rails(), &report) == 57 && !existing.starts);
    puts("PASS: Run131 exact photographed L_VAL readback false refusal and extra high-byte precheck reproduced");
}
'''
        execute(directory, 'run131-hfi-protocol-reproducer', old_pll, flags, 'clang++')
        old_clock = (PATCHES / 'gmu-clock-test.cpp').read_text().split('int main()', 1)[0]
        old_clock = old_clock.replace('#include "GmuClockSeq.h"',
            '#include "' + str(DEVICE / 'patches/run130/GmuClockSeq.h') + '"')
        old_clock += '''
int main() {
    Port model;
    model.global[4] = 0; model.global[0x18] |= 1U << 25;
    FairladyGmuClockReport report;
    assert(gmuClockSequence(model, rails(), &report) == 53);
    assert(report.phase == 2 && report.offset == 0x100004 && report.sample == 0 && report.parentMHz == 600);
    assert(model.writes.empty() && model.globalWrites.empty());
    puts("PASS: Run130 rejects a vendor vote-mode GPLL0 with OPMODE0 before any clock programming");
}
'''
        execute(directory, 'run130-vote-opmode-reproducer', old_clock, flags, 'clang++')
        execute(directory, 'gmu-rails', (PATCHES / 'gmu-rails-test.cpp').read_text(),
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
        old_rails = (PATCHES / 'gmu-rails-test.cpp').read_text().split('int main()', 1)[0]
        old_rails = old_rails.replace('#include "GmuRailsSeq.h"',
            '#include "' + str(DEVICE / 'patches/run128/GmuRailsSeq.h') + '"')
        old_rails += '''
int main() {
    Port model; model.allowMaskedTrigger = true;
    FairladyGmuRailsReport report;
    assert(gmuRailsSequence(model, &report) == 37 && report.acknowledgements == 3);
    assert(model.registers[0xd04] & 1U);
    assert(!(model.read32(0xd04) & 1U) && model.registers[0xd00 + model.wait + 8] == 1);
    puts("PASS: Run128 masked completion falsely times out with both ARC ACKs and a ready TCS");
}
'''
        execute(directory, 'run128-masked-completion-reproducer', old_rails,
                ['-std=c++17', '-Wall', '-Wextra', '-Werror'], 'clang++')
        lock_source = (PATCHES / 'GmuRails.cpp').read_text().split('static unsigned rpmh_guard;', 1)[1].split('namespace {', 1)[0]
        lock_source = '#include <cassert>\n#include "RpmhGuard.h"\nstatic unsigned rpmh_guard, sleeps;\nstatic void IOSleep(unsigned value) { assert(value == 1); sleeps++; }\n' + lock_source
        lock_source += '''
static bool early() { FairladyRpmhGuard owner; assert(owner); return true; }
int main() {
    assert(early() && !rpmh_guard && !sleeps);
    { FairladyRpmhGuard first; assert(first && rpmh_guard);
      { FairladyRpmhGuard second; assert(!second && sleeps == 1000); }
      assert(rpmh_guard); }
    assert(!rpmh_guard && early());
}
'''
        execute(directory, 'rpmh-actual-lock', lock_source,
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
        gpu_start = (PATCHES / 'GpuStart.cpp').read_text()
        checkpoint_scope = gpu_start.split('static void fairlady_gpu_thread(void *, wait_result_t)\n{\n', 1)[1].split('    gpu_phase = "preflight";', 1)[0]
        checkpoint_model = '''#include <cassert>
static volatile unsigned gpu_checkpoint_ready;
static void worker(bool early) {
''' + checkpoint_scope + '''
    __atomic_store_n(&gpu_checkpoint_ready, 1U, __ATOMIC_RELEASE);
    if (early) return;
    assert(gpu_checkpoint_ready == 1);
}
int main() {
    worker(true); assert(!gpu_checkpoint_ready);
    worker(false); assert(!gpu_checkpoint_ready);
}
'''
        execute(directory, 'checkpoint-scope', checkpoint_model, flags, 'clang++')
        order = ['FairladyGpuPowerOn(', 'FairladyGmuRailsInitialize(', 'FairladyGmuClockInitialize(',
                 'FairladyGmuCxInitialize(', 'FairladyGmuBusInitialize(', 'FairladyGmuLoad(', 'FairladyGmuMemoryTest(', 'FairladyGmuBoot(']
        positions = [gpu_start.index(name) for name in order]
        assert positions == sorted(positions)
        arc_format = gpu_start[gpu_start.index('    if (__atomic_load_n(&gmu_rails_state'):gpu_start.index('    if (__atomic_load_n(&gmu_memory_state', gpu_start.index('extern "C" void fairlady_gmu_progress_line'))]
        arc_format = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include "GmuRailsSeq.h"\nstatic unsigned gmu_rails_state = 1, gmu_clock_state = 0;\nstatic FairladyGmuRailsReport gmu_rails;\nstatic void line(char *buffer, size_t capacity) {\n' + arc_format + '}\n'
        arc_format += '''
int main() {
    gmu_rails.phase = 5; gmu_rails.cx = {0x30000, 9, 384, 13};
    gmu_rails.mx = {0x30004, 9, 384, 13}; gmu_rails.acknowledgements = 3; gmu_rails.reset = 1;
    gmu_rails.tcsStatus = 1; gmu_rails.irqStatus = 1;
    char text[192]; line(text, sizeof(text));
    assert(!strcmp(text, "GMUV s=5/0 cx=30000/9 mx=30004/9 v=180/180 a=3 h=1/1 tcs=0 rst=1"));
    assert(strlen(text) < 100);
    gmu_rails.phase = 4; gmu_rails.result = 37; line(text, sizeof(text));
    assert(strstr(text, "GMUV s=4/37"));
    char shortText[5] = {}; line(shortText, sizeof(shortText)); assert(!shortText[4]);
}
'''
        execute(directory, 'arc-actual-hud', arc_format,
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')

        clock_format = gpu_start[gpu_start.index('    if (__atomic_load_n(&gmu_clock_state'):gpu_start.index('    if (__atomic_load_n(&gmu_rails_state')]
        clock_format = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include "GmuClockSeq.h"\nstatic unsigned gmu_clock_state = 1, gmu_cx_state = 0;\nstatic FairladyGmuClockReport gmu_clock;\nstatic void line(char *buffer, size_t capacity) {\n' + clock_format + '}\n'
        clock_format += '''
int main() {
    gmu_clock.phase = 8; gmu_clock.lock = 1; gmu_clock.reset = 1; gmu_clock.voteMode = 1;
    gmu_clock.gmuConfig = 0x100201; gmu_clock.hubConfig = 0x100603;
    char text[192]; line(text, sizeof(text));
    assert(!strcmp(text, "GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1"));
    assert(strlen(text) < 100);
    gmu_clock.phase = 2; gmu_clock.result = 53; gmu_clock.parentMHz = 600;
    gmu_clock.offset = 0x100018; gmu_clock.sample = 0x407;
    line(text, sizeof(text));
    assert(strstr(text, "GMUCK s=2/53 lock=1 gp=600/0/0/0/0 at=100018 v=407 rst=1"));
    char shortText[5] = {}; line(shortText, sizeof(shortText)); assert(!shortText[4]);
}
'''
        execute(directory, 'clock-actual-hud', clock_format, flags, 'clang++')

        boot_format = gpu_start[gpu_start.index('    if (__atomic_load_n(&gmu_boot_state'):gpu_start.index('    if (__atomic_load_n(&gmu_clock_state')]
        boot_format = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include "GmuBootSeq.h"\nstatic unsigned gmu_boot_state = 1;\nstatic FairladyGmuBootReport gmu_boot;\nstatic void line(char *buffer, size_t capacity) {\n' + boot_format + '}\n'
        boot_format += '''
int main() {
    gmu_boot.phase = 8; gmu_boot.fwResult = 0x100; gmu_boot.hfiStatus = 1; gmu_boot.ack = 2;
    char text[192]; line(text, sizeof(text));
    assert(!strcmp(text, "GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=0 v=0"));
    assert(strlen(text) < 100);
    gmu_boot.phase = 12; gmu_boot.ack = 6;
    gmu_boot.context.totalKiB = 19708; gmu_boot.context.aqeKiB = 16;
    gmu_boot.context.gmemKiB = 18432; gmu_boot.context.slices = 7;
    line(text, sizeof(text));
    assert(!strcmp(text, "GMUB s=12/0 fw=100 ack=6 mem=0/0K cn=0 rst=0"));
    assert(strlen(text) < 100);
    gmu_boot.ack = 2;
    gmu_boot.phase = 4; gmu_boot.result = 75; gmu_boot.reset = 1; line(text, sizeof(text));
    assert(strstr(text, "GMUB s=4/75") && strstr(text, "rst=1"));
    gmu_boot.captured = 1; gmu_boot.bootMark = 0x0114;
    gmu_boot.smmuFsr = 8; gmu_boot.smmuFar = 0x123456789ULL; gmu_boot.smmuSyndrome = 0x10;
    line(text, sizeof(text));
    assert(!strcmp(text, "GMUB s=4/75 fw=100 b=114 fs=8/0 va=123456789 sy=10 ao=0 rst=1"));
    assert(strlen(text) < 100);
    gmu_boot.phase = 6; gmu_boot.result = 83; gmu_boot.replyStatus = 5;
    line(text, sizeof(text));
    assert(strstr(text, "ack=2 d=0 e=5") && !strstr(text, " b="));
    char small[5] = {}; line(small, sizeof(small)); assert(!small[4]);
}
'''
        execute(directory, 'boot-actual-hud', boot_format, flags, 'clang++')
        execute(directory, 'gmu-cx', (PATCHES / 'gmu-cx-test.cpp').read_text(),
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
        previous_counter = (PATCHES / 'gmu-cx-test.cpp').read_text().split('int main()', 1)[0]
        previous_counter = previous_counter.replace('#include "GmuCxSeq.h"',
            '#include "' + str(DEVICE / 'patches/run126/GmuCxSeq.h') + '"')
        previous_counter += '''
int main() {
    Port model;
    FairladyGmuCxReport report;
    assert(gmuCxPrerequisites(model, &report) == 27);
    assert(model.seedReads == 6 && !model.liveReads && model.gpuTicks > model.seed);
    assert(report.firstTick == report.lastTick && model.reset == 1 && model.enabled);
    puts("PASS: Run126 wrongly rejects static seed readback while the real GMUCX AO counter advances");
}
'''
        execute(directory, 'run126-seed-readback-reproducer', previous_counter,
                ['-std=c++17', '-Wall', '-Wextra', '-Werror'], 'clang++')
        gmu_image = DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin'
        context_binary = directory / 'gmu-context'
        subprocess.run(['clang++', '-g', '-fsanitize=address,undefined', '-std=c++17',
            '-Wall', '-Wextra', '-Werror', str(PATCHES / 'gmu-context-test.cpp'), '-o', str(context_binary)], check=True)
        subprocess.run([str(context_binary), str(gmu_image.with_name('gen80200_sqe.fw'))], check=True)
        gmu_source = directory / 'gmu-load.cpp'
        gmu_binary = directory / 'gmu-load'
        gmu_source.write_text((PATCHES / 'gmu-load-test.cpp').read_text())
        subprocess.run(['clang++', '-g', '-fsanitize=address,undefined', '-std=c++17',
            '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES), str(gmu_source), '-o', str(gmu_binary)], check=True)
        subprocess.run([str(gmu_binary), str(gmu_image)], check=True)
        for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
            subprocess.run(['clang', '-g', '-fsanitize=address,undefined', '-std=c11',
                '-Wall', '-Wextra', '-Werror', '-c', str(PATCHES / 'arm-smmu' / (name + '.c')),
                '-o', str(directory / (name + '.o'))], check=True)
        execute(directory, 'gmu-services', (PATCHES / 'gmu-services-test.cpp').read_text(),
            flags + ['-g', '-fsanitize=address,undefined', str(directory / 'ArmSmmu4K.o')], 'clang++')
        old_csw = (PATCHES / 'gmu-services-test.cpp').read_text().split('int main()', 1)[0]
        old_csw = old_csw.replace('#include "GmuServices.h"',
            '#include "' + str(DEVICE / 'patches/run147/GmuServices.h') + '"')
        old_csw += '''
int main() {
    Backing backing;
    auto memory = prepare();
    FairladyGmuMemRequest request = {0, 0x33f, 4, 0, 12, 0, 0x13f000, 0};
    assert(gmuServiceAllocate(backing, memory, &request) == 90 && !memory.count && !backing.commits);
    puts("PASS: exact Run147 photographed nonsecure CSW allocation false refusal reproduced");
}
'''
        execute(directory, 'run147-csw-refusal', old_csw,
            flags + ['-g', '-fsanitize=address,undefined', str(directory / 'ArmSmmu4K.o')], 'clang++')
        execute(directory, 'gmu-permissions', (PATCHES / 'gmu-permissions-test.cpp').read_text(),
            flags + [str(directory / 'ArmSmmu4K.o')], 'clang++')
        memory_binary = directory / 'gmu-memory'
        subprocess.run(['clang++', '-g', '-fsanitize=address,undefined', '-std=c++17',
            '-Wall', '-Wextra', '-Werror', str(PATCHES / 'gmu-memory-test.cpp'),
            str(directory / 'ArmSmmu4K.o'), str(directory / 'ArmSmmu4KContext.o'), '-o', str(memory_binary)], check=True)
        subprocess.run([str(memory_binary), str(gmu_image)], check=True)
        previous = (PATCHES / 'gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
        previous = previous.replace('#include "GmuMemoryTestSeq.h"',
            '#include "' + str(DEVICE / 'patches/run120/GmuMemoryTestSeq.h') + '"')
        previous += '''
int main() {
    ArmSmmu4KConfig config = {32, 36, tablePhysical, 1024};
    ArmSmmu4KRange range = {0x4000, arenaPhysical, 4096, 7, 1, 3};
    ArmSmmu4KResult tables;
    assert(ArmSmmu4KBuild(&config, &range, 1, tableData, 16, &tables) == ArmSmmu4KSuccess);
    Model model;
    for (unsigned bank = 0; bank < 8; bank++) model.put32((32 + bank) * 4096, 0x1066);
    FairladyGmuTranslationReport report;
    assert(gmuTestTranslations(model, 0x40000, config, tables, &range, 1, &report) == 3);
    assert(model.writes.empty() && report.bank == 0xffffffffu);
    puts("PASS: Run120 rejects all disabled-but-configured banks before any write");
}
'''
        execute(directory, 'run120-bank-reproducer', previous,
            ['-std=c++17', '-I' + str(PATCHES), str(directory / 'ArmSmmu4K.o'),
             str(directory / 'ArmSmmu4KContext.o')], 'clang++')
        legacy = previous.split('int main()', 1)[0].replace('patches/run120/GmuMemoryTestSeq.h',
            'patches/run121/GmuMemoryTestSeq.h')
        legacy += '''
int main() {
    Model model;
    model.allowLegacyReads = true;
    FairladyEcatsState report;
    assert(qcomEcatsBegin(model, 0x4c017e18, 20, &report) == 14);
    assert(model.writes.empty() && model.tbuWrites.empty());
    assert(!(model.tbu[0x410 / 8] & 1u) && !model.tbuRead64(0x418) && !model.tbu[0x448 / 8]);
    puts("PASS: Run121 ARM-TBU precheck falsely rejects an idle QTB500 register model");
}
'''
        execute(directory, 'run121-legacy-tbu-reproducer', legacy,
            ['-std=c++17', '-I' + str(PATCHES), str(directory / 'ArmSmmu4K.o'),
             str(directory / 'ArmSmmu4KContext.o')], 'clang++')
        encoded = previous.split('int main()', 1)[0].replace('patches/run120/GmuMemoryTestSeq.h',
            'patches/run122/GmuMemoryTestSeq.h')
        encoded += '''
int main() {
    ArmSmmu4KConfig config = {32, 36, tablePhysical, 1024};
    ArmSmmu4KRange range = {0x4000, arenaPhysical, 4096, 7, 1, 3};
    ArmSmmu4KResult tables;
    assert(ArmSmmu4KBuild(&config, &range, 1, tableData, 16, &tables) == ArmSmmu4KSuccess);
    Model model;
    model.put32(0x20, 0x4c017e18);
    FairladyGmuTranslationReport report;
    assert(gmuTestTranslations(model, 0x40000, config, tables, &range, 1, &report) == 9);
    assert(report.tested == 0 && report.restored == 1 && model.ecatsCalls == 1);
    assert(report.lastPar == arenaPhysical << 12 && report.lastPar >> 12 == arenaPhysical);
    puts("PASS: Run122 mask-only comparison rejects the correctly encoded QTB500 physical address");
}
'''
        execute(directory, 'run122-qtb-pa-reproducer', encoded,
            ['-std=c++17', '-I' + str(PATCHES), str(directory / 'ArmSmmu4K.o'),
             str(directory / 'ArmSmmu4KContext.o')], 'clang++')
        upstream = (PATCHES / 'upstream/peripherals-test.cpp').read_text()
        protocol = upstream[upstream.index('static void descriptor('):upstream.index('struct MMIO {')]
        protocol += upstream[upstream.index('static void touch()'):upstream.index('static void buttons()')]
        protocol = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include <vector>\n#include <utility>\n#include "S3910.h"\n#include "Reports.h"\n' + protocol
        protocol = protocol.replace('assert(r.size()==n);memcpy(p,r.data(),n);return 0;', 'assert(r.size()>=n);for(size_t extra=n;extra<r.size();extra++)assert(r[extra]==0x5a);memcpy(p,r.data(),n);return 0;')
        protocol += '\nint main() { descriptor(touchDescriptor,sizeof(touchDescriptor),true); touch(); touchV2(); edgeContacts(); puts("PASS: actual TouchComm v1/v2, CRC/retries/limits, touch identity/contact release"); }\n'
        protocol_flags = ['-std=c++17', '-I' + str(PATCHES / 'upstream'), str(PATCHES / 'upstream/S3910.c')]
        execute(directory, 'touchcomm', protocol, protocol_flags, 'clang++')
        strict_flags = ['-std=c++17', '-I' + str(PATCHES / 'upstream'), str(PATCHES / 'upstream/S3910.c')]
        execute(directory, 'v1-layout', (PATCHES / 'v1-layout-test.cpp').read_text(), strict_flags, 'clang++')
        old_source = directory / 'S3910-old.cpp'
        old_source.write_text((DEVICE / 'patches/run108/upstream/S3910.c').read_text())
        old_binary = directory / 'old-v1-reproducer'
        subprocess.run(['clang++', '-g', '-fsanitize=address,undefined', '-std=c++17',
            '-I' + str(PATCHES / 'upstream'), str(DEVICE / 'patches/run109/v1-layout-test.cpp'), str(old_source), '-o', str(old_binary)], check=True)
        subprocess.run([str(old_binary), '--expect-old'], check=True)
        geni = (PATCHES / 'upstream/geni-spi-test.c').read_text().replace('../GeniSpi.h', 'GeniSpi.h')
        execute(directory, 'geni-spi', geni, ['-std=c11', '-I' + str(PATCHES / 'upstream'), str(PATCHES / 'upstream/GeniSpi.c')])
        functions = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-display-trace.py'))['function']
        driver = (PATCHES / 'FairladyTouch.cpp').read_text()
        preflight = driver[driver.index('        unsigned count = read(0x20)'):driver.index('        UfsSmmuPlan plan =')]
        smmu = (PATCHES / 'touch-dma-test.cpp').read_text().replace('@PREFLIGHT@', preflight)
        execute(directory, 'touch-dma', smmu, ['-std=c++17', '-I' + str(PATCHES / 'upstream')], 'clang++')
        adapter = functions(driver, 'transfer', 'int ') + functions(driver, 'readTouch', 'static int ')
        adapter_source = '''#include <cassert>
#include <cstdint>
#include <cstring>
#include "GeniSpi.h"
#include "S3910.h"
static unsigned calls;
static int result;
static uint32_t fairlady_touch_sample, fairlady_touch_header, fairlady_touch_version, fairlady_touch_command;
static int geni_transfer(geni_spi *spi, const uint8_t *tx, uint8_t *rx, size_t size, int keep) {
    assert(tx && rx && !keep);
    for (size_t index=0; index<size; index++) assert(tx[index]==0xff);
    memset(rx,0xa5,size); calls++; spi->snap_irq=0x1234; return result;
}
struct FairladyTouch {
    geni_spi spi={}; s3910 controller={}; bool dmaExposed=false;
#define geni_spi_transfer geni_transfer
''' + adapter + '''
#undef geni_spi_transfer
};
int main() {
    FairladyTouch device; uint8_t bytes[S3910_PAYLOAD_MAX+8]={};
    assert(!device.readTouch(&device,bytes,4) && calls==1 && fairlady_touch_header==0xa5a5a5a5);
    assert(device.readTouch(&device,bytes,sizeof(bytes))==-90 && calls==1);
    assert(device.readTouch(&device,nullptr,4)==-22 && device.readTouch(&device,bytes,0)==-22);
    device.spi.use_dma=1; result=-110;
    assert(device.readTouch(&device,bytes,4)==-110 && device.dmaExposed && fairlady_touch_sample==0x1234);
}
'''
        execute(directory, 'actual-read-adapter', adapter_source, ['-std=c++17', '-I' + str(PATCHES / 'upstream')], 'clang++')
        release = functions(driver, 'releaseContacts', 'void ')
        peer = (PATCHES / 'v1-layout-test.cpp').read_text()
        peer = peer[peer.index('struct V1Controller {'):peer.index('int main(')]
        recovery = (PATCHES / 'tick-recovery-test.cpp').read_text().replace('@PEER@', peer)
        recovery = recovery.replace('@RELEASE@', release).replace('@TICK@', functions(driver, 'tick', 'static void '))
        execute(directory, 'actual-timer-recovery', recovery, strict_flags, 'clang++')
        release_source = '#include <cassert>\n#include "S3910.h"\nstruct Driver { s3910_frame previous={}; unsigned calls=0; void send(const s3910_frame &frame) {calls++;previous=frame;}\n' + release
        release_source += '\n}; int main() { Driver driver; driver.releaseContacts(); assert(!driver.calls); driver.previous.contact[3].active=1; driver.releaseContacts(); assert(driver.calls==1); driver.releaseContacts(); assert(driver.calls==1); }\n'
        execute(directory, 'real-contact-release-only', release_source, ['-std=c++17', '-I' + str(PATCHES / 'upstream')], 'clang++')
        fixtures = DEVICE / 'drivers/BootProgress/Test'
        console = (fixtures / 'console.c').read_text().replace('#include "../BootProgress.c"',
            '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console)
        original = (fixtures / 'scanout-hud.c').read_text()
        decoder = original[original.index('static void decode('):original.index('\nint main(void)')]
        source = (DEVICE / 'patches/run106/compact-hud.c').read_text().replace('@DECODE@', decoder).replace('RUN106', 'RUN156')
        source = 'unsigned test_gpu_on;\n' + source
        source = source.replace('assert(HUD_ROWS == 4);', 'assert(HUD_ROWS == 6);')
        source = source.replace('4 * LINE + 4 * 28', '4 * LINE + 6 * 28')
        source = source.replace('strstr(text, "SW5 c/l/d/e=")', 'strstr(text, "TOUCH ready")')
        source = source.replace('"UI BB X=1 E=1"', '"UI BB=1/1"')
        source = source.replace('assert(strstr(text, "AKS RAM on=1") && !strstr(text, "STALE"));',
            'assert(strstr(text, "AKS RAM on=1") && !strstr(text, "STALE"));\n'
            '            test_gpu_on = 1;\n'
            '            scanout_overlay();\n'
            '            decode(text, sizeof(text));\n'
            '            assert(strstr(text, "RUN156 RAM=4096/4096M DATA=4/0 init=208 W=OFF GPU A840 need-fw fw=0/4"));\n'
            '            assert(strstr(text, "GMUM E=3 n=11 pg=167 cb=20 hw=167/167 sid=5 on=1"));\n'
            '            assert(strstr(text, "GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=0 v=0"));\n'
            '''            if (screen_width >= 960) {
                boot_progress_gpu_checkpoint("GPUX live s=24 W=3d02070 v=0");
                memcpy(snapshot, pixels, bytes);
                const unsigned checkpoint_barriers = test_barriers;
                boot_progress_gpu_checkpoint("GPUX live s=24 W=3d02071 v=0");
                size_t checkpoint_changed = 0;
                for (unsigned vertical = 0; vertical < screen_height; vertical++) {
                    for (unsigned horizontal = 0; horizontal < screen_width; horizontal++) {
                        size_t position = (size_t)vertical * screen_width + horizontal;
                        if (pixels[position] == snapshot[position]) continue;
                        assert(vertical >= 4 * LINE + (HUD_ROWS - 1) * 28);
                        assert(vertical < 4 * LINE + HUD_ROWS * 28);
                        checkpoint_changed++;
                    }
                }
                assert(checkpoint_changed && checkpoint_changed <= 12 * 28);
                assert(test_barriers == checkpoint_barriers + 1);
                memcpy(snapshot, pixels, bytes);
                boot_progress_gpu_checkpoint("GPUX live s=24 W=3d02071 v=0");
                assert(!memcmp(snapshot, pixels, bytes));
                panic_state = 1;
                boot_progress_gpu_checkpoint("GPUX must not cover panic");
                assert(!memcmp(snapshot, pixels, bytes)); panic_state = 0;
                scanout_gate = 1;
                boot_progress_gpu_checkpoint("GPUX must not race scanout");
                assert(!memcmp(snapshot, pixels, bytes)); scanout_gate = 0;
            }
            test_gpu_on = 0;
'''
            '            scanout_overlay();')
        exit_check = 'assert(strstr(text, "UI BB=1/1"));'
        source = source.replace(exit_check, exit_check + '''
        boot_progress_exit(210, "SpringBoard", 0x100, 6, 1);
        char reason[180];
        scanout_service_line(0, reason, sizeof(reason));
        assert(strstr(reason, "SB=1/1 st=100 ns=6 c=1"));
''')
        source += '\nvoid fairlady_input_start(void) {}\nvoid fairlady_touch_start(void) {}\nvoid fairlady_gpu_start(void) {}\n'
        source += 'void fairlady_touch_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "TOUCH ready r=0 v=0 n=3 f=3 c=2 b=1f e=1 x=100 y=200"); }\n'
        source += 'void fairlady_gpu_status_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "%s", test_gpu_on ? "GPU A840 need-fw fw=0/4" : ""); }\n'
        source += 'void fairlady_gpu_probe_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "GMUM E=3 n=11 pg=167 cb=20 hw=167/167 sid=5 on=1"); }\n'
        source += 'void fairlady_gmu_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "%s", test_gpu_on ? "GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=0 v=0" : ""); }\n'
        hud_flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
            '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
            '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
            '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
            '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_LSD_LONGRUN=1',
            '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1', '-DXNU_FAIRLADY_SWAP_PATH=1',
            '-DXNU_FAIRLADY_GPU_PROBE=1']
        execute(directory, 'compact-hud', source, hud_flags)
        panic_fixture = (fixtures / 'panic-layout.c').read_text()
        read_screen = panic_fixture[panic_fixture.index('static void read_screen('):panic_fixture.index('static void write_frame(')]
        panic = (PATCHES / 'panic-first.c').read_text().replace('@DECODE@', read_screen)
        execute(directory, 'panic-first', panic, hud_flags)
    nativeadreno = DEVICE.parent / 'NativeAdreno-fairlady'
    gpu_tests = CURRENT / 'analysis/nativeadreno-host-tests'
    subprocess.run(['python3', str(nativeadreno / 'scripts/test-host.py'), '--output', str(gpu_tests)], check=True)
    gpu_report = json.loads((gpu_tests / 'report.json').read_text())
    assert gpu_report['passed'] and gpu_report['results']['preflight'] == dict(build_returncode=0, test_returncode=0)
    gpu_start = (PATCHES / 'GpuStart.cpp').read_text()
    assert 'const bool gpuHealthy = FairladyGpuCheck(&gpuNext)' in gpu_start
    assert 'health != kIOReturnSuccess || !FairladyGpuCheck' not in gpu_start
    begin = gpu_start.index('    if (__atomic_load_n(&gpu_exec_state')
    end = gpu_start.index('    if (__atomic_load_n(&gmu_boot_state', begin)
    fixture = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include "GmuBootSeq.h"\n#include "GpuExecSeq.h"\n#include "GpuSqeObserve.h"\nstatic struct { unsigned groups = 2; } gmu_bus;\nstatic unsigned gpu_exec_state=1;\nstatic FairladyGpuExecReport gpu_exec;\nstatic FairladyGmuBootReport gmu_boot;\nstatic void line(char *buffer,size_t capacity) {\n' + gpu_start[begin:end] + '}\n'
    fixture += '''
int main() {
    char text[192];
    gpu_exec.phase=30; gpu_exec.bank=19; gpu_exec.tested=gpu_exec.total=69;
    gpu_exec.cpReady=1; gpu_exec.zap.authenticated=1; gpu_exec.fence=0x47505538;
    line(text,sizeof(text));
    assert(strstr(text,"GPUX s=30/0 cb=19 hw=69/69 cp=1 zap=1 fence=47505538"));
    assert(strlen(text)<110);
    gpu_exec.phase=23; gpu_exec.result=104; gpu_exec.oob=0x80000000;
    gpu_exec.gx=3; gpu_exec.powerReason=3; gmu_boot.fwResult=0x100;
    gpu_exec.smmuFsr=0x400; gpu_exec.gmuReset=1;
    line(text,sizeof(text)); assert(strstr(text,"o=80000000 gx=3 d=3") && strlen(text)<110);
    gpu_exec.phase=27; gpu_exec.result=108; gpu_exec.zap.phase=6; gpu_exec.zap.result=125;
    gpu_exec.zap.status=0xffffffffffffffffULL; gpu_exec.gmuReset=1;
    line(text,sizeof(text)); assert(strstr(text,"z=6/125") && strlen(text)<110);
    gpu_exec.phase=21; gpu_exec.result=101; gpu_exec.mmuPhase=4; gpu_exec.mmuResult=9;
    gpu_exec.smmuFar=0x80000000; gpu_exec.rawPar=0x130000000000ULL;
    line(text,sizeof(text)); assert(strstr(text,"m=4/9") && strlen(text)<110);
}
'''
    with tempfile.TemporaryDirectory(prefix='run156-gpu-hud-') as temporary:
        execute(Path(temporary), 'actual-gpu-exec-hud', fixture,
            ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
    nativeufs = DEVICE.parent / 'NativeUfs-fairlady'
    ufs_tests = CURRENT / 'analysis/nativeufs-host-tests'
    subprocess.run(['python3', str(nativeufs / 'scripts/test-host.py'), '--output', str(ufs_tests)], check=True)
    ufs_report = json.loads((ufs_tests / 'report.json').read_text())
    assert ufs_report['passed'] and all(value == dict(build_returncode=0, test_returncode=0)
                                        for value in ufs_report['results'].values())
    firmware = runpy.run_path(str(PATCHES / 'gpu-firmware.py'))
    with tempfile.TemporaryDirectory(prefix='fairlady-run156-fw-') as firmware_temporary:
        directory = Path(firmware_temporary)
        empty_source = directory / 'firmware-empty'
        empty_report, empty_assets = firmware['inspect'](empty_source)
        assert empty_report['provided'] is False and not empty_assets
        empty_output = directory / 'FirmwareEmpty.cpp'
        firmware['generate'](empty_assets, empty_output)
        assert 'fairlady_gpu_firmware_count __attribute__((used)) = 0;' in empty_output.read_text()
        complete_source = directory / 'firmware-complete'
        complete_source.mkdir()
        for name in firmware['NAMES']:
            (complete_source / name).write_bytes(b'\x7fELF' + b'\x5a' * 124)
        full_report, full_assets = firmware['inspect'](complete_source)
        assert full_report['provided'] and len(full_assets) == 4 and full_report['elf_magic_every_file']
        assert all(value['bytes'] == 128 for value in full_report['files'].values())
        full_output = directory / 'FirmwareFull.cpp'
        firmware['generate'](full_assets, full_output)
        generated = full_output.read_text()
        assert 'fairlady_gpu_firmware_count __attribute__((used)) = 4;' in generated
        assert all('"%s"' % name in generated for name in firmware['NAMES'])
        oversized = directory / 'firmware-oversized'
        oversized.mkdir()
        for name in firmware['NAMES']:
            (oversized / name).write_bytes(b'\x7fELF' + b'\x5a' * 124)
        (oversized / firmware['NAMES'][0]).write_bytes(b'\x7fELF' + b'\x5a' * (5 * 1024**2))
        oversize_report, oversize_assets = firmware['inspect'](oversized)
        assert not oversize_report['provided'] and not oversize_assets
        assert oversize_report['invalid'][0]['reason'] == 'size'
    runpy.run_path(str(PATCHES / 'counter-assembly.py'))['main']()
    runpy.run_path(str(PATCHES / 'nc-memory-assembly.py'))['main']()
    runpy.run_path(str(PATCHES / 'firmware-bootstrap.py'))['main']()
    disassembly = subprocess.check_output(['llvm-objdump', '--macho', '--disassemble',
        str(CURRENT / 'build/fairlady/gpu/GmuBoot.o')], text=True)
    assert re.search(r'mrs[^\\n]*cntpct_el0', disassembly, re.I)
    assert re.search(r'mrs[^\\n]*cntfrq_el0', disassembly, re.I)
    report = dict(asan_ubsan=True,
                  gpu_lease_guards_before_oob_after_power_loss_and_reset_exercised=True,
                  gpu_ucode_actual_allocator_readonly_unprivileged_instruction_ecats_exercised=True,
                  gpu_raw_pending_busy_poll_and_capture_no_gx_exercised=True,
                  gpu_cp_smmu_aperture_exact_args_resume_failure_and_pre_cp_gate_exercised=True,
                  actual_raw_queue_publication_and_doorbell_checkpoint_order_exercised=True,
                  vendor_ahb_timeout_before_timer_and_five_readbacks_exercised=True,
                  gpu_checkpoint_single_row_changed_glyph_and_panic_gate_exercised=True,
                  gpu_checkpoint_cleared_on_all_worker_returns_exercised=True,
                  aqe_explicit_disable_ack_start_all256_offsets_and_profile_gate_exercised=True,
                  aqe_disable_secure_request_and_negative_ack_still_fail_closed=True,
                  csw_kind4_exact_photographed_request_and_real_gpu_pte_pages_exercised=True,
                  csw_start_all256_offsets_secure_and_oversize_refusal_exercised=True,
                  run147_nonsecure_csw_false_refusal_reproduced=True,
                  aqe_seven_command_start_all256_offsets_and_negative_ack_exercised=True,
                  gen8_context_fault_full255_queue_wrap_bounds_and_packed_sections_exercised=True,
                  aqe_bases_readback_refusal_before_raw_exercised=True,
                  actual_gpu_mmio_adapter_all206_writes_and_gx_states_exercised=True,
                  gpu_reserved_cb0_and_live_sid0_refusal_before_any_write_exercised=True,
                  gpu_pre_sqe_halts_release_and_old_halt_retention_reproduced=True,
                  gpu_all64_protection_slots_and_latched_failure_exercised=True,
                  run142_bcr_false_power_gate_and_dropped_high_writes_reproduced=True,
                  gpu_complete_cp_execution_sequence_and_ten_failure_phases_exercised=True,
                  real_zap_elf_metadata_pas13_resume_and_auth_failure_exercised=True,
                  gpu_sid0_and_exec_pte_validation_preserves_sid5_bank20=True,
                  owned_only_raw_gpu_packets_and_device_written_fence_exercised=True,
                  immutable_4263_page_service_heaps_and_all_ecats_exercised=True,
                  real_inactive_gpu_tables_permissions_alignment_and_retention_exercised=True,
                  start_six_command_services_all256_queue_positions_exercised=True,
                  runtime_health_late_ack_and_fault_reset_exercised=True,
                  gmu_vendor_privileged_ap00_and_scoped_execute_leaves_exercised=True,
                  gmu_real_167_page_test_uses_production_permission_helper=True,
                  gmu_138_privileged_instruction_ecats_and_failure_rollback_exercised=True,
                  vendor_clock_before_cx_security_timer_and_firmware_order_verified=True,
                  all_143_tcm_payload_words_and_interior_corruption_exercised=True,
                  failure_snapshot_before_reset_and_smmu_fields_preserved=True,
                  compact_failure_mark_fault_hud_exercised=True,
                  run134_exact_ao7f_readback_false_rejection_reproduced=True,
                  ao_mask_all_seven_bits_required_and_reserved_bits_ignored=True,
                  ao_mask_unreadable_or_ignored_write_refused_before_release=True,
                  nc_actual_allocator_cached_and_uncached_paths_exercised=True,
                  nc_volatile32_copy_zero_readback_and_alignment_exercised=True,
                  nc_target_macho_and_actual_memory_ir_exercised=True,
                  gen8_cold_registers_fresh_fw_and_hfi_ready_exercised=True,
                  run137_get_gpuclk_no_entry_reproduced=True,
                  actual_sqe_context_and_live_slice_vrb_exercised=True,
                  hwsched_kprof_core_five_commands_and_per_phase_errors_exercised=True,
                  run138_generic_three_word_false_refusal_reproduced=True,
                  command_specific_generic_and_value_ack_matrix_exercised=True,
                  all_256_ring_positions_with_three_word_ack_exercised=True,
                  unserviced_requests_duplicate_acks_and_post_ack_faults_refused=True,
                  hfi_perf_bw_vendor_tables_and_runtime_database_exercised=True,
                  hfi_two_correlated_ack_wrap_padding_and_negative_refusal_exercised=True,
                  hfi_corrupt_indices_packets_wrong_ack_and_errors_refused=True,
                  gmu_clock_memory_gic_guard_and_reset_isolation_exercised=True,
                  gmu_monotonic_counter_deadlines_and_macho_instructions_exercised=True,
                  actual_boot_hud_and_six_row_layout_exercised=True,
                  vrb_and_drop_trace_167_page_memory_exercised=True,
                  run131_exact_lval_readback_false_refusal_reproduced=True,
                  taycan_lval_functional_masks_and_optional_high_byte_exercised=True,
                  opaque_analog_writes_and_functional_lock_validation_exercised=True,
                  pcal_field23_16_only_when_needed_and_corner_bound_exercised=True,
                  run130_vote_mode_opmode_false_rejection_reproduced=True,
                  gpll0_manual_and_vote_mode_separated=True,
                  gpll0_owned_vote_bit_preserves_other_clients=True,
                  gpll0_vote_lock_timeout_and_no_downvote_exercised=True,
                  shared_parent_final_stability_exercised=True,
                  gen8_clock_calibration_lock_and_scoped_rcg_exercised=True,
                  shared_gpll0_and_live_foreign_pll_preserved=True,
                  clock_rails_reset_ownership_and_timeout_refusals_exercised=True,
                  actual_clock_hud_and_six_row_layout_exercised=True, scoped_gpio9_avdd_and_vddi_1800mv=True,
                  run128_masked_completion_false_timeout_reproduced=True,
                  tcs_completion_gate_gic_refusal_and_timeout_mask_exercised=True,
                  arc_aux_indices_boot_floor_and_active_fresh_ack_exercised=True,
                  arc_malformed_busy_partial_and_timeout_refusals_exercised=True,
                  actual_rpmh_guard_bounds_and_scope_release_exercised=True,
                  actual_arc_hud_and_six_row_layout_exercised=True,
                  distinct_seed_and_live_counter_with_frozen_refusal_exercised=True,
                  run126_static_seed_false_failure_reproduced=True,
                  macho_counter_instructions_and_run125_regression_exercised=True,
                  paired_pmic_identity_stability_and_invalid_types_exercised=True,
                  wrong_owner_duplicate_identity_readback_and_timeouts_refused=True,
                  exact_l4b_e0_unique_vrm_lookup=True, rsc_v2_v3_v4_active_only=True,
                  canoe_clock_and_correct_pin_offset=True, original_touchcomm_v1_v2_exercised=True,
                  original_geni_pio_and_se_dma_exercised=True, actual_read_adapter_exercised=True,
                  smmu_geometry_conflicts_and_owned_high_dma_exercised=True, six_row_hud_gpucc_probe_gmu_tcm_and_fault_priority=True,
                  exact_v1_negotiated_trailer_lengths=True, old_fixed_length_overread_reproduced=True,
                  corrupt_reports_bounded_not_silently_ignored=True, empty_failure_report_not_injected=True,
                  actual_timer_recovers_after_500_errors=True, backoff_capped_at_250_ms=True,
                  first_springboard_exit_reason_exercised=True,
                  gpu_preflight_status_row_composed=True,
                  gpu_preflight_asan_ubsan_passed=True,
                  gpu_firmware_missing_and_complete_sets_handled=True, nativeufs_host_tests_passed=True, gpu_power_sequence_exercised=True, gmu_tcm_loader_exercised=True,
                  ufs_first_error_and_end_preserved=True, gmu_ddr_plan_copy_and_atos_exercised=True,
                  gmu_run120_nonzero_disabled_bank_rejection_reproduced=True,
                  gmu_disabled_nonzero_sctlr_and_clear_first_exercised=True,
                  gmu_routed_enabled_banks_preserved=True, gmu_no_bank_diagnostics_exercised=True,
                  qcom_ecats_142_pages_with_nonzero_disabled_sctlr_exercised=True,
                  qtb500_64bit_fence_input_done_and_full_pa_exercised=True,
                  qtb500_busy_timeout_fault_restore_exercised=True,
                  qtb500_legacy_arm_tbu_mmio_forbidden=True,
                  run121_wrong_arm_tbu_layout_reproduced=True,
                  qtb500_field_get_mask_and_shift_exercised=True,
                  qtb500_encoded_hardware_example_exercised=True,
                  run122_mask_only_rejection_reproduced=True,
                  qtb500_decoded_and_expected_failure_fields_exercised=True,
                  gen8_hfi_17_headers_64k_log_and_queue_geometry_exercised=True,
                  retained_sid5_167_pages_and_route_change_rollback_exercised=True,
                  hfi_registers_require_reset_and_verify_readback=True,
                  standard64_gpu_scm_init9_and_x6_resume_exercised=True,
                  cx_timer_progress_irq_restoration_and_failures_exercised=True,
                  legacy_gpio_1_9_layout_scoped_and_readback_exercised=True,
                  panic_caller_and_raw_format_visible_before_formatter=True,
                  panic_report_repaint_idempotent_and_marked=True,
                  hardware_tested=False)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
