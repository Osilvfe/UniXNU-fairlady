#include <IOKit/IOBufferMemoryDescriptor.h>
#include "GmuMemory.h"

struct FairladyGpuFirmware {
    const char *name;
    const uint8_t *data;
    size_t bytes;
};
static FairladyGpuFirmware fairlady_gpu_firmware[2];
static constexpr size_t fairlady_gpu_firmware_count = 2;
static constexpr uint64_t lowerPhysical = tablePhysical + sizeof(tableData) + 4096;
static uint64_t lowerData[512];
static std::vector<uint8_t> arena;
static IOBufferMemoryDescriptor arenaDescriptor, lowerDescriptor;
static IOBufferMemoryDescriptor *arenaMemory = &arenaDescriptor, *gpuLowerMemory;
static uint64_t gpuLowerPhysical, gpuTablePhysical = tablePhysical, serviceArenaPhysical = arenaPhysical;
static uint64_t *gpuTables = tableData;
static size_t serviceArenaBytes;
static ArmSmmu4KResult gpuTableResult, gpuLowerResult;
static FairladyGmuServiceMemory serviceMemory;
static bool gpuTablesActive, failLower;
static unsigned gpuInputBits, lowerPublishes;
static Model smmu;
struct GmuWindow {
    uint32_t read32(size_t) { return 1; }
};
static GmuWindow gmu;

static uint8_t *allocate(size_t bytes, IOBufferMemoryDescriptor **memory, uint64_t *physical)
{
    assert(bytes == 4096);
    if (failLower) return nullptr;
    memset(lowerData, 0, sizeof(lowerData));
    lowerDescriptor = {reinterpret_cast<uint8_t *>(lowerData), lowerPhysical, sizeof(lowerData)};
    *memory = &lowerDescriptor;
    *physical = lowerPhysical;
    return lowerDescriptor.host;
}

static void publish(void *buffer, size_t bytes)
{
    if (buffer == lowerData) {
        assert(bytes == sizeof(lowerData));
        for (auto entry : lowerData) assert(!entry);
        lowerPublishes++;
    } else {
        assert(buffer == tableData && bytes && bytes <= sizeof(tableData));
    }
}

@@METHODS@@

static void reset(unsigned code)
{
    FairladyGmuMemoryPlan plan = {};
    plan.count = 1;
    plan.bytes = 0xa7000;
    plan.regions[0] = {0x4000, 4096, 0};
    assert(gmuAddServiceMemory(&plan, &serviceMemory));
    arena.assign(plan.bytes, 0);
    serviceArenaBytes = plan.bytes;
    arenaDescriptor = {arena.data(), arenaPhysical, arena.size()};
    gpuLowerMemory = nullptr;
    gpuLowerPhysical = 0;
    gpuLowerResult = {};
    gpuTableResult = {};
    gpuTablesActive = failLower = false;
    lowerPublishes = 0;
    gpuInputBits = gmuGpuInputBits(0x1011 | code << 8);
    smmu = Model();
    smmu.requestedStream = 0;
    smmu.put32(0x20, 0x4c017e18);
    smmu.put32(0x24, 0x40000018);
    smmu.put32(0x28, 0x1011 | code << 8);
    smmu.put32(0x800, 0);
    smmu.put32(0x804, 0x80000005);
    smmu.put32(0xc04, 20);
    smmu.put32(0x34000, 1);
    smmu.put32(0x808, 0x80000002);
    smmu.put32(0xc08, 2);
    smmu.put32(0x22000, 1);
    smmu.put32(0x80c, 0x80000001);
    smmu.put32(0xc0c, 1);
}

static std::vector<uint8_t> readFirmware(const char *path)
{
    FILE *stream = fopen(path, "rb");
    assert(stream);
    assert(!fseek(stream, 0, SEEK_END));
    const long bytes = ftell(stream);
    assert(bytes > 8 && !fseek(stream, 0, SEEK_SET));
    std::vector<uint8_t> image(bytes);
    assert(fread(image.data(), 1, image.size(), stream) == image.size());
    fclose(stream);
    return image;
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    const auto sqe = readFirmware(argv[1]), aqe = readFirmware(argv[2]);
    fairlady_gpu_firmware[0] = {"gen80200_sqe.fw", sqe.data(), sqe.size()};
    fairlady_gpu_firmware[1] = {"gen80200_aqe.fw", aqe.data(), aqe.size()};
    assert(gmuGpuTableAddress(gmuGpuGlobalBase) == UINT64_C(0xffffff8000000000));
    assert(!gmuGpuTableAddress(gmuGpuGlobalBase - 1));
    assert(!gmuGpuTableAddress(gmuGpuGlobalBase + gmuGpuGlobalBytes));
    assert(!gmuGpuTableAddress(UINT64_C(0xffffff8000000000)));
    assert(!gmuGpuTableAddress(0x100000));
    for (unsigned code = 0; code < 6; code++) {
        reset(code);
        FairladyGpuBootMemory memory = {};
        if (code < 2) {
            assert(!FairladyGpuPrepareMemory(&memory));
            assert(!gpuTablesActive && !memory.frozen && smmu.writes.empty());
            continue;
        }
        FairladyGmuMemRequest request = {0, 0x33f, 4, 0, 17, 0, 8192, 16};
        FairladyGmuServiceReport report = {};
        assert(!FairladyGmuAllocate(&request, &report));
        assert(request.gpuAddress >= gmuGpuGlobalBase + gmuGpuServiceOffset);
        assert(request.gpuAddress >> 32 == 0x1ff80 && request.gmuAddress);
        assert(!(request.gpuAddress & 0xffffU) && !(request.gmuAddress & 0xffffU));
        assert((UINT64_C(0x80000000) + serviceMemory.pools[gmuServicePoolIndex(request.flags)].offset) & 0xffffU);
        const unsigned count = serviceMemory.count;
        assert(!FairladyGmuAllocate(&request, &report) && serviceMemory.count == count);
        uint32_t reply[11] = {};
        gmuServiceReply(request, reply);
        assert(reply[2] == uint32_t(request.gpuAddress) && reply[3] == request.gpuAddress >> 32);
        assert(FairladyGpuPrepareMemory(&memory));
        assert(memory.sqe.address == gmuGpuBootRegion(0xf0000000).address);
        assert(memory.aqe.address == gmuGpuBootRegion(0xf0000001).address);
        assert(!memcmp(const_cast<const uint32_t *>(memory.sqe.host), sqe.data() + 4, sqe.size() - 4));
        assert(!memcmp(const_cast<const uint32_t *>(memory.aqe.host), aqe.data() + 4, aqe.size() - 4));
        assert(gpuTableResult.upper_region == 1 && gpuTableResult.start_level == 1);
        assert(gpuLowerResult.root_physical == lowerPhysical && gpuLowerResult.leaf_pages == 0);
        assert(lowerPublishes == 1 && !memory.frozen && !gpuTablesActive);
        assert(FairladyGpuActivateMemory(&memory));
        assert(memory.frozen && memory.translation.attached && memory.translation.bank == 0);
        assert(memory.translation.tested == gpuTableResult.leaf_pages);
        assert(memory.translation.executeTested == (memory.sqe.bytes + memory.aqe.bytes) / 4096);
        const size_t context = memory.translation.context;
        assert((smmu.read64(context + 0x20) & UINT64_C(0xffffffffffff)) == lowerPhysical);
        assert((smmu.read64(context + 0x28) & UINT64_C(0xffffffffffff)) == tablePhysical);
        const uint32_t tcr = smmu.read32(context + 0x30);
        assert(!(tcr & ((1U << 7) | (1U << 23))));
        assert((tcr & 63U) == 25 && ((tcr >> 16) & 63U) == 25);
        assert(smmu.translate(context, gmuGpuTableAddress(memory.sqe.address)) == arenaPhysical + serviceMemory.entries[1].offset);
        assert((smmu.lastLeaf & 0xc0U) == 0xc0 && !(smmu.lastLeaf & (UINT64_C(3) << 53)));
        assert(smmu.translate(context, 0x100000) == 1);
        const uint64_t savedLower = smmu.read64(context + 0x20);
        smmu.write64(context + 0x20, UINT64_C(0x555) << 48);
        assert(smmu.translate(context, gmuGpuTableAddress(memory.sqe.address)) == arenaPhysical + serviceMemory.entries[1].offset);
        smmu.write64(context + 0x20, savedLower);
        assert(smmu.read32(0x804) == 0x80000005 && smmu.read32(0xc04) == 20 && smmu.read32(0x34000) == 1);
        assert(smmu.read32(0x808) == 0x80000002 && smmu.read32(0xc08) == 2 && smmu.read32(0x22000) == 1);
        assert(smmu.read32(0x80c) == 0x80000001 && smmu.read32(0xc0c) == 1);
        assert(!FairladyGpuPrepareMemory(&memory) && !FairladyGpuActivateMemory(&memory));
        request.gmuHandle = 100;
        request.gpuAddress = request.gmuAddress = request.hostHandle = 0;
        assert(FairladyGmuAllocate(&request, &report) == 92);
        assert(!request.gpuAddress);
    }
    reset(5);
    FairladyGpuBootMemory noLower = {};
    failLower = true;
    assert(!FairladyGpuPrepareMemory(&noLower) && !gpuTablesActive && !lowerPublishes);
    reset(5);
    FairladyGpuBootMemory badReadback = {};
    assert(FairladyGpuPrepareMemory(&badReadback));
    smmu.corruptUpper = true;
    assert(!FairladyGpuActivateMemory(&badReadback));
    assert(badReadback.translation.result == 7 && !badReadback.translation.attached && !smmu.ecatsCalls);
    assert(!FairladyGpuActivateMemory(&badReadback));
    reset(5);
    FairladyGpuBootMemory noInstruction = {};
    assert(FairladyGpuPrepareMemory(&noInstruction));
    smmu.instructionFault = true;
    assert(!FairladyGpuActivateMemory(&noInstruction) && !noInstruction.translation.attached);
    for (unsigned power = 12; power <= 21; power++) {
        reset(5);
        FairladyGmuServiceReport report = {};
        FairladyGmuMemRequest request = {0, 0x33f, 4, 0, 17, 0, 4096, power};
        assert(!FairladyGmuAllocate(&request, &report));
        const uint64_t mask = (UINT64_C(1) << power) - 1;
        assert(!(request.gpuAddress & mask) && !(request.gmuAddress & mask));
        request = {0, 0x33f, 4, 0, 18, 0, 4096, power};
        if (power == 21) {
            assert(FairladyGmuAllocate(&request, &report) == 91 && !request.gpuAddress);
            continue;
        }
        assert(!FairladyGmuAllocate(&request, &report));
        assert(!(request.gpuAddress & mask) && !(request.gmuAddress & mask));
    }
    puts("PASS: actual allocator/firmware copy/prepare/activation, 49-bit HFI globals, canonical TTBR1 PTEs, real empty TTBR0, instruction ECATS, TTBR0 replacement independence, SID1/2/5 retention, bad width/readback/allocation/freeze/fault refusal");
}
