import json
from pathlib import Path
import runpy
import subprocess

DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run170/analysis'


def main(fixture, cpp, objects):
    method = runpy.run_path(str(DEVICE / 'patches/run169/gpu-adapter-test.py'))['method']
    source = (DEVICE / 'out/current/run167/analysis/actual-memory.cpp').read_text()
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    for marker in ('struct ServiceBacking', 'int FairladyGmuAllocate(', 'static bool gpuOwnBuffer(',
                   'bool FairladyGpuPrepareMemory(', 'bool FairladyGpuActivateMemory('):
        source = source.replace(method(source, marker), method(memory, marker), 1)
    source = source.replace('static uint64_t tableData[', 'alignas(4096) static uint64_t tableData[')
    source = source.replace('static uint64_t lowerData[', 'alignas(4096) static uint64_t lowerData[')
    arena = r'''
struct AlignedArena {
    uint8_t *host = nullptr;
    size_t bytes = 0;
    void assign(size_t length, unsigned value) {
        free(host); void *allocated = nullptr;
        assert(!posix_memalign(&allocated, 4096, length));
        host = static_cast<uint8_t *>(allocated); bytes = length; memset(host, value, bytes);
    }
    uint8_t *data() { return host; }
    size_t size() const { return bytes; }
    ~AlignedArena() { free(host); }
};
static AlignedArena arena;'''
    source = '#include <cstdlib>\n' + source.replace('static std::vector<uint8_t> arena;', arena)
    declarations = r'''
static IOBufferMemoryDescriptor tableDescriptor = {reinterpret_cast<uint8_t *>(tableData), tablePhysical, sizeof(tableData)};
static IOBufferMemoryDescriptor *tableMemory = &tableDescriptor, *gpuTableMemory = &tableDescriptor;
static uint64_t gmuTablePhysical = tablePhysical;
static FairladyGpuHostReport hostReport;
static unsigned hostReportReady;
static bool failHostCache;
static uint64_t gpuHostTranslation(uintptr_t address) {
    for (const auto *buffer : {&arenaDescriptor, &tableDescriptor, &lowerDescriptor}) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(buffer->host);
        if (address >= base && address - base < buffer->bytes) {
            const uint64_t attribute = buffer == &arenaDescriptor && !failHostCache ? 0xc : 0xff;
            return attribute << 56 | (buffer->physical + address - base);
        }
    }
    return 1;
}
'''
    for marker in ('struct HostPort', 'static bool verifyHostBuffer(', 'static bool publishHostReport(',
                   'static bool verifyHostGraph(', 'bool FairladyGpuHostStatus('):
        declarations += method(memory, marker) + (';\n' if marker.startswith('struct') else '\n')
    source = source.replace('struct ServiceBacking', declarations + '\nstruct ServiceBacking', 1)
    source = source.replace('gpuTablesActive = failLower = false;', 'gpuTablesActive = failLower = failHostCache = false; hostReportReady = 0;')
    negative = r'''
    reset(2);
    failHostCache = true;
    FairladyGpuBootMemory rejected = {};
    assert(!FairladyGpuPrepareMemory(&rejected));
    FairladyGpuHostReport failure = {};
    assert(FairladyGpuHostStatus(&failure) && failure.kind == 4 && failure.region == 1);
    assert(!gpuTablesActive && !rejected.frozen && smmu.writes.empty());
'''
    source = source.replace('    for (unsigned code = 0; code < 6; code++) {', negative + '\n    for (unsigned code = 0; code < 6; code++) {')
    target = ANALYSIS / 'actual-memory.cpp'
    target.write_text(source)
    executable = ANALYSIS / 'actual-memory'
    subprocess.run(cpp + [str(target)] + objects + ['-o', str(executable)], check=True)
    firmware = DEVICE / 'out/inputs/gpu-firmware/21H461'
    command = [str(executable), str(firmware / 'gen80200_sqe.fw'), str(firmware / 'gen80200_aqe.fw')]
    result = subprocess.run(command, check=True, capture_output=True, text=True)
    print(result.stdout, end='')
    return dict(command=command, stdout=result.stdout, actual_memory_and_host_gate_exercised=True)
