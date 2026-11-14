#include <GpuNativeVm.h>
#include <GpuNativeSubmit.h>
#include <GpuNativeRegisterRead.h>
#include <GpuNativePacket.h>
#include <vector>

static void testNativeVm()
{
    const uint32_t legacy = reset();
    assert(!gpuNativeVmAvailable(gpuVm));
    VmPort port;
    assert(!gpuNativeVmActivate(port, gpuVm, true));
    assert(gpuVmFree(gpuVm, legacy) && gpuNativeVmActivate(port, gpuVm, true));
    uint64_t pages[1025];
    for (unsigned index = 0; index < 1025; index++) pages[index] = UINT64_C(0x80000000) + uint64_t(index) * 8192;
    const uint64_t address = gpuVmAddress + 0x1ff000;
    assert(!gpuNativeVmChange(port, gpuVm, 100, address, pages, 1025, 1, 2, true));
    assert(gpuVmAudit(gpuVm) && gpuVm.live.tables.leaf_pages == 1025);
    assert(synchronize[0] == 1 && synchronize[1] == 1);
    assert(!gpuNativeVmActivate(port, gpuVm, false));
    assert(gpuNativeVmChange(port, gpuVm, 101, address, pages, 1, 3, 2, true) == 281);
    assert(gpuNativeVmChange(port, gpuVm, 101, address, nullptr, 1025, 0, 0, false) == 281);
    for (unsigned index = 0; index < 1025; index++) {
        const uint64_t leaf = *gpuVmLeaf(gpuVm, address + uint64_t(index) * 4096);
        assert((leaf & 0x380) == 0x280);
        assert((leaf & UINT64_C(0x0000fffffffff000)) == pages[index]);
    }
    auto *leaf = gpuVmLeaf(gpuVm, address);
    *leaf ^= 0x80; assert(!gpuVmAudit(gpuVm)); *leaf ^= 0x80;
    assert(!gpuNativeVmChange(port, gpuVm, 100, address, nullptr, 1025, 0, 0, false));
    for (unsigned index = 0; index < 128; index++) {
        pages[0] = UINT64_C(0x90000000) + uint64_t(index) * 8192;
        assert(!gpuNativeVmChange(port, gpuVm, index + 1, gpuVmAddress + uint64_t(index) * 4096, pages, 1, 3, 3, true));
    }
    assert(gpuVmAudit(gpuVm) && gpuVm.live.tables.leaf_pages == 128);
    for (unsigned index = 128; index; index--)
        assert(!gpuNativeVmChange(port, gpuVm, index, gpuVmAddress + uint64_t(index - 1) * 4096, nullptr, 1, 0, 0, false));
    assert(gpuVmAudit(gpuVm) && !gpuVm.live.tables.leaf_pages && gpuNativeVmActivate(port, gpuVm, false));
    gpuVm.live.generation = 400;
    gpuVm.syncs = 800;
    assert(gpuNativeVmAvailable(gpuVm));
    gpuVm.nativePages[0].owner = 99;
    assert(!gpuNativeVmAvailable(gpuVm));
    gpuVm.nativePages[0] = {};
    assert(gpuNativeVmAvailable(gpuVm));
    for (unsigned fault : {1U, 2U, 3U, 4U, 6U}) {
        assert(gpuVmFree(gpuVm, reset()));
        VmPort fresh;
        assert(gpuNativeVmActivate(fresh, gpuVm, true));
        mode = fault;
        assert(gpuNativeVmChange(fresh, gpuVm, 1, gpuVmAddress, pages, 1, 3, 2, true));
        assert(gpuVm.poisoned && gpuVm.live.poisoned);
        assert(smmu.registers[0xc00] == gpuSmmuBlockedRoute && smmu.registers[0xc04] == gpuSmmuBlockedRoute);
    }
    puts("PASS: Native ABI VM 128 BOs, 1025 scattered RO pages, both CB TLBs, ownership/legacy isolation, PTE tamper, reverse retirement and five quarantine failures");
}

struct NativeSnapshotPort {
    std::map<uint64_t, std::vector<uint32_t>> objects;
    const volatile uint32_t *command(uint64_t address, uint64_t bytes)
    {
        auto found = objects.find(address);
        return found != objects.end() && bytes <= found->second.size() * 4 ? found->second.data() : nullptr;
    }
    bool range(uint64_t address, uint64_t bytes, bool)
    {
        for (auto &object : objects) if (!(address & 3) && address >= object.first &&
            address - object.first < object.second.size() * 4 && bytes <= object.second.size() * 4 - (address - object.first)) return true;
        return false;
    }
    bool packet(unsigned opcode, const volatile uint32_t *data, unsigned words) { return gpuNativePacket(*this, opcode, data, words); }
};

struct NativeReadPort {
    uint64_t base = 0x40000000, bytes = 8;
    bool writable = true;
    bool range(uint64_t address, uint64_t count, bool write) {
        return writable && write && address >= base && address - base < bytes && count <= bytes - (address - base);
    }
};

static void testNativeSnapshots()
{
    NativeReadPort reads;
    uint32_t packet[] = {0x8e7 | (2U << 18) | (1U << 30), 0x40000000, 0};
    assert(gpuNativeRegisterRead(reads, packet, 3));
    reads.bytes = 4;
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    reads.bytes = 8; reads.writable = false;
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    reads.writable = true; packet[0] = 0x2000;
    assert(gpuNativeRegisterRead(reads, packet, 3));
    packet[0] = 0x2000 | (0xfffU << 18); reads.bytes = 4096;
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    reads.bytes = 16380; assert(gpuNativeRegisterRead(reads, packet, 3));
    packet[0] |= 1U << 30;
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    reads.bytes = 16384; assert(gpuNativeRegisterRead(reads, packet, 3));
    packet[0] = 0xffff | (2U << 18);
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    packet[0] = 0x8e6;
    assert(!gpuNativeRegisterRead(reads, packet, 3));
    assert(!gpuNativeRegisterRead(reads, packet, 2));
    NativeSnapshotPort port;
    port.objects[0x40001000] = {gpuType7(0x10, 1), 0x12345678};
    port.objects[0x40000000] = {gpuType4(0x8500, 1), 0x777,
        gpuType7(0x43, 3), 2, 0x40001000, 0, gpuType7(0x3f, 3), 0x40001000, 0, 2};
    std::vector<uint32_t> storage(GPU_NATIVE_SNAPSHOT_WORDS);
    uint32_t completion = 0;
    FairladyGpuNativeProgram program = {};
    program.host = storage.data(); program.fenceHost = &completion;
    program.address = 0x43e00000; program.fence = 0x43fff000; program.used = GPU_NATIVE_ROOT_WORDS;
    uint64_t copied = 0;
    assert(gpuNativeSnapshot(port, program, 0x40000000, 10, 0, &copied));
    assert(copied == program.address + GPU_NATIVE_ROOT_WORDS * 4);
    assert(storage[GPU_NATIVE_ROOT_WORDS + 4] != 0x40001000);
    const auto saved = storage;
    port.objects[0x40001000][1] = 0;
    port.objects[0x40000000][1] = 0;
    assert(storage == saved);
    for (unsigned opcode : {0x48U, 0x53U, 0x54U, 0x56U, 0x5fU, 0x66U, 0x6bU}) {
        port.objects[0x40000000] = {gpuType7(opcode, 1), 0};
        program.used = GPU_NATIVE_ROOT_WORDS;
        assert(!gpuNativeSnapshot(port, program, 0x40000000, 2, 0, &copied));
    }
    port.objects[0x40000000] = {gpuType4(0x8e7, 1), 0};
    assert(!gpuNativeSnapshot(port, program, 0x40000000, 2, 0, &copied));
    port.objects[0x40000000] = {gpuType7(0x3f, 3), 0x40000000, 0, 4};
    assert(!gpuNativeSnapshot(port, program, 0x40000000, 4, 0, &copied));
    program.used = GPU_NATIVE_SNAPSHOT_WORDS;
    assert(!gpuNativeSnapshot(port, program, 0x40001000, 2, 0, &copied));
    program.used = GPU_NATIVE_ROOT_WORDS + 10; program.rejectedCount = 0;
    program.host[0] = gpuType7(0x3f, 3);
    program.host[1] = uint32_t(program.address + GPU_NATIVE_ROOT_WORDS * 4);
    program.host[2] = uint32_t((program.address + GPU_NATIVE_ROOT_WORDS * 4) >> 32);
    program.host[3] = 10;
    program.pending = program.stamp = 1; program.words = 4;
    assert(gpuNativeSeal(program) && gpuNativeSealedRoot(program));
    uint32_t envelope[GPU_NATIVE_RAW_WORDS];
    assert(gpuNativeEnvelope(program, envelope) && gpuOwnedNativeCommand(envelope, GPU_NATIVE_RAW_WORDS, 131, program));
    assert(envelope[17] == gpuType7(0x43, 3) && envelope[18] == (1U << 18));
    envelope[23] ^= 4;
    assert(!gpuOwnedNativeCommand(envelope, GPU_NATIVE_RAW_WORDS, 131, program));
    puts("PASS: Native immutable nested IB/draw-state relocation, overwritten original buffers, protected opcode/register refusal, cycle/depth/budget bounds and exact private-fence HWSCHED envelope");
}
