#include "GmuMemoryAccess.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <array>
#include <map>
#include <string>
#include <vector>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#define FAIRLADY_GPU_SECURE_PLATFORM_H

static void securePublish(const void *, size_t);
static uint32_t secureRead32(uintptr_t);
static uint64_t secureRead64(uintptr_t);
static void secureWrite32(uintptr_t, uint32_t);
static void secureWrite64(uintptr_t, uint64_t);
static void secureSmc64(uint64_t values[8]);
static uint64_t pte(uint64_t address);
#include "GpuSecureMemory.cpp"

namespace mock {
static std::string scenario;
static std::vector<IOBufferMemoryDescriptor *> buffers;
static std::vector<IOMemoryMap *> maps;
static std::array<uint8_t, 0x68000> gmu;
static std::array<uint8_t, 0x40000> smmu;
static std::array<uint8_t, 0x1000> tbu;
static unsigned translations, probeWrites, smmuBeforeProbe = UINT32_MAX;
static unsigned allocations, smcs, assignments, publishes, writes, sleeps, polls;
static bool bridge, enabled, protectedData;
static std::map<uint64_t, unsigned> owners;
static std::array<uint8_t, 256> publishedPacket;
static std::vector<std::vector<uint64_t>> calls;

static void store32(uintptr_t address, uint32_t value) { memcpy(reinterpret_cast<void *>(address), &value, 4); }
static void store64(uintptr_t address, uint64_t value) { memcpy(reinterpret_cast<void *>(address), &value, 8); }
static uintptr_t smmuAddress(size_t offset) { assert(offset < smmu.size()); return uintptr_t(smmu.data()) + offset; }
static uintptr_t tbuAddress(size_t offset) { assert(offset < tbu.size()); return uintptr_t(tbu.data()) + offset; }
static uintptr_t gmuAddress(size_t offset) { assert(offset < gmu.size()); return uintptr_t(gmu.data()) + offset; }
static uint64_t word(const uint8_t *host, unsigned bytes)
{
    uint64_t value = 0;
    for (unsigned index = 0; index < bytes; index++) value |= uint64_t(host[index]) << (8 * index);
    return value;
}
static uint8_t *resolve(uint64_t physical, size_t bytes)
{
    for (auto *buffer : buffers)
        if (physical >= buffer->physical && physical - buffer->physical <= buffer->bytes &&
            bytes <= buffer->bytes - (physical - buffer->physical)) return buffer->host + physical - buffer->physical;
    assert(false);
    return nullptr;
}
static void initialize()
{
    store64(tbuAddress(0x410), 0x200);
    if (scenario == "tbu-busy") store64(tbuAddress(0x410), 0x201);
    if (scenario == "tbu-unreadable") store64(tbuAddress(0x410), UINT64_MAX);
    for (unsigned index = 0; index < 3; index++) store64(tbuAddress(0x430 + index * 8), 0x500 + index);
    store32(smmuAddress(0x20), (1U << 30) | (1U << 27) | (1U << 26) | 8);
    store32(smmuAddress(0x24), (4U << 28) | 24);
    store32(smmuAddress(0x28), 0x1210);
    const unsigned streams[] = {5, 0, 1};
    const unsigned banks[] = {20, 0, 1};
    for (unsigned index = 0; index < 3; index++) {
        store32(smmuAddress(0x800 + index * 4), 0x80000000U | streams[index]);
        store32(smmuAddress(0xc00 + index * 4), banks[index]);
        store32(smmuAddress((32 + banks[index]) * 4096), 1);
        store64(smmuAddress((32 + banks[index]) * 4096 + 0x20), uint64_t(0x100 + banks[index]) << 48);
    }
    store32(gmuAddress(0x1f800 * 4 - 0x37000), scenario == "cold-gmu" ? 0 : 1);
    store32(gmuAddress(gpuGfxPowerClockStatus * 4 - 0x37000), scenario == "cold-gx" ? 0 : 1);
    if (scenario == "sid2-busy" || scenario == "sid2-mask-busy")
        store32(smmuAddress(0x80c), scenario == "sid2-busy" ? 0x80000002U : 0x80020000U);
    if (scenario == "asid-busy") {
        store32(smmuAddress(36 * 4096), 1);
        store64(smmuAddress(36 * 4096 + 0x28), UINT64_C(0x102) << 48);
    }
}
}

IOBufferMemoryDescriptor *IOBufferMemoryDescriptor::inTaskWithOptions(int task, IOOptionBits options,
    size_t bytes, size_t alignment)
{
    assert(task == kernel_task && options == 7 && alignment == 4096);
    mock::allocations++;
    if (mock::scenario == "alloc-fail") return nullptr;
    void *host = nullptr;
    assert(posix_memalign(&host, alignment, bytes) == 0);
    memset(host, 0xaa, bytes);
    const uint64_t physical = mock::scenario == "overlap" ? UINT64_C(0x800000000) :
        UINT64_C(0x900000000) + mock::allocations * UINT64_C(0x400000);
    auto *buffer = new IOBufferMemoryDescriptor{static_cast<uint8_t *>(host), physical, bytes};
    mock::buffers.push_back(buffer);
    return buffer;
}

IOReturn IOBufferMemoryDescriptor::prepare()
{
    return mock::scenario == "prepare-fail" ? kIOReturnError : kIOReturnSuccess;
}

uint64_t IOBufferMemoryDescriptor::getPhysicalSegment(unsigned offset, IOByteCount *contiguous, IOOptionBits options)
{
    assert(!offset && options == kIOMemoryMapperNone);
    *contiguous = mock::scenario == "short-segment" ? bytes - 1 : bytes;
    return physical;
}

IODeviceMemory *IODeviceMemory::withRange(uint64_t physical, size_t bytes)
{
    return new IODeviceMemory{physical, bytes};
}

IOMemoryMap *IODeviceMemory::map(IOOptionBits options)
{
    assert(options == (kIOMapAnywhere | kIOMapInhibitCache));
    if (physical == 0x3de8000 && mock::scenario == "tbu-map-fail") return nullptr;
    if (physical == 0x3de8000 && mock::scenario == "probe-route-stale")
        mock::store32(mock::smmuAddress(0x80c), UINT32_C(0x80000007));
    if (physical == 0x3de8000 && mock::scenario == "probe-prefault")
        mock::store32(mock::smmuAddress(backend.active->domain.context + 0x58), 0x408);
    const uintptr_t host = physical == kGmuWindowBase ? uintptr_t(mock::gmu.data()) :
        physical == 0x3de8000 ? uintptr_t(mock::tbu.data()) : uintptr_t(mock::smmu.data());
    assert((physical == kGmuWindowBase && bytes == kGmuWindowBytes) || (physical == 0x3da0000 && bytes == 0x40000) || (physical == 0x3de8000 && bytes == 0x1000));
    auto *mapping = new IOMemoryMap{host};
    mock::maps.push_back(mapping);
    return mapping;
}

void IOSleep(unsigned milliseconds) { assert(milliseconds == 30); mock::sleeps++; }
void IODelay(unsigned microseconds) { assert(microseconds == 1); mock::polls++; }
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned, uint32_t, uint64_t) {}
bool FairladyGmuServicesReady(const FairladyGmuMemoryReport &memory) { return memory.status == 0; }

static void securePublish(const void *host, size_t bytes)
{
    mock::publishes++;
    if (host == backend.data.host) assert(!mock::protectedData);
    if (host == backend.metadata.host && bytes == 256)
        memcpy(mock::publishedPacket.data(), host, 256);
}

static uint32_t secureRead32(uintptr_t address)
{
    if (mock::scenario == "tlb-timeout" && address == mock::smmuAddress(34 * 4096 + 0x7f4)) return 1;
    uint32_t value;
    memcpy(&value, reinterpret_cast<void *>(address), 4);
    return value;
}

static uint64_t secureRead64(uintptr_t address)
{
    uint64_t value;
    memcpy(&value, reinterpret_cast<void *>(address), 8);
    return value;
}

static void secureWrite32(uintptr_t address, uint32_t value)
{
    mock::writes++;
    assert(backend.secureBackingReady());
    assert(address >= uintptr_t(mock::smmu.data()) && address < uintptr_t(mock::smmu.data()) + mock::smmu.size());
    const size_t offset = address - uintptr_t(mock::smmu.data());
    assert(offset == 0xc0c || offset == 0x80c || offset == 0x1808 || offset == 0x1008 ||
        (offset >= 34 * 4096 && offset < 35 * 4096));
    if (offset == 34 * 4096 + 0x58) value = 0x400;
    mock::store32(address, value);
    if (mock::scenario == "fault-after-route" && offset == 0xc0c && value == 2)
        mock::store32(mock::smmuAddress(34 * 4096 + 0x58), 0x408);
}

static void secureWrite64(uintptr_t address, uint64_t value)
{
    if (address >= uintptr_t(mock::tbu.data()) && address < uintptr_t(mock::tbu.data()) + mock::tbu.size()) {
        const size_t offset = address - uintptr_t(mock::tbu.data());
        assert(backend.active->phase == 8 && mock::protectedData && backend.secureBackingReady());
        if (mock::smmuBeforeProbe == UINT32_MAX) mock::smmuBeforeProbe = mock::writes;
        assert(mock::smmuBeforeProbe == mock::writes);
        assert(offset == 0x410 || offset == 0x430 || offset == 0x438 || offset == 0x440 || offset == 0x448);
        mock::probeWrites++;
        mock::store64(address, value);
        if (offset == 0x410) {
            const bool stuck = mock::scenario == "tbu-resume-fail" && mock::translations;
            mock::store64(mock::tbuAddress(0x418), stuck ? 1U :
                mock::scenario == "tbu-halt-timeout" ? 0U : value & 1U);
        }
        if (offset == 0x448 && value) {
            assert(value == 1 && mock::word(mock::tbu.data() + 0x430, 8) == 2);
            assert(mock::word(mock::tbu.data() + 0x438, 8) == 0x2408);
            assert(mock::owners.at(backend.data.physical) == 10);
            const uint64_t requested = mock::word(mock::tbu.data() + 0x440, 8);
            const uint64_t leaf = pte(requested);
            assert((leaf & 3U) == 3 && (leaf & (UINT64_C(1) << 54)) && (leaf & 0xc0U) == 0);
            uint64_t physical = leaf & UINT64_C(0x0000fffffffff000);
            if (mock::scenario == "probe-alias") physical += 4096;
            const bool timeout = mock::scenario == "probe-timeout";
            mock::store64(mock::tbuAddress(0x450), timeout ? 0 : 1);
            mock::store64(mock::tbuAddress(0x458), timeout ? 0 :
                mock::scenario == "probe-fault" ? 0x21 : physical << 12);
            mock::translations++;
            if (mock::scenario == "probe-fault")
                mock::store32(mock::smmuAddress(backend.active->domain.context + 0x58), 0x408);
            if (mock::scenario == "probe-global")
                mock::store32(mock::smmuAddress(0x48), 2);
            if (mock::scenario == "probe-cold-lost")
                mock::store32(mock::gmuAddress(0x1f800 * 4 - 0x37000), 0);
        }
        return;
    }
    mock::writes++;
    assert(backend.secureBackingReady());
    assert(address == mock::smmuAddress(34 * 4096 + 0x20) || address == mock::smmuAddress(34 * 4096 + 0x28));
    if (mock::scenario == "domain-writefail") return;
    mock::store64(address, value);
}

static void secureSmc64(uint64_t values[8])
{
    using namespace fairlady_gpu_secure;
    mock::calls.emplace_back(values, values + 8);
    mock::smcs++;
    const uint64_t function = values[0];
    values[0] = 0;
    if (function == availableFunction) {
        assert(values[1] == 1);
        values[1] = mock::scenario == "bridge-unavailable" ? 0 : 1;
        return;
    }
    if (function == 0x42000c1c) {
        assert(values[1] == 0 && !mock::assignments);
        mock::enabled = mock::scenario != "bridge-enable-error";
        values[1] = mock::enabled ? 0 : 5;
        return;
    }
    if (function == 0x42000c1e) {
        assert(mock::enabled && !mock::assignments && values[1] == 4);
        assert(values[2] == (backend.metadata.physical | 6) && values[3] == values[2]);
        assert(values[4] == 0x1200 && values[5] == 3);
        mock::bridge = mock::scenario != "bridge-create-error";
        values[1] = mock::bridge ? 0 : 5;
        values[2] = mock::scenario == "zero-handle" ? 0 : 0x12345;
        return;
    }
    assert(function == assignFunction && values[1] == 0x1117 && mock::bridge && backend.bridgeReady);
    assert(!memcmp(mock::publishedPacket.data(), backend.metadata.host, 256));
    assert(values[2] == backend.metadata.physical + 64 && values[3] == 16);
    assert(values[4] == backend.metadata.physical && values[5] == backend.metadata.physical + 192);
    const auto *region = mock::resolve(values[2], 16);
    const uint64_t target = mock::word(region, 8), bytes = mock::word(region + 8, 8);
    const auto *extra = mock::resolve(values[5], 56);
    assert(mock::word(extra, 8) == 4 && mock::word(extra + 8, 8) == backend.metadata.physical + 128);
    assert(mock::word(mock::resolve(values[4], 4), 4) == 3);
    const auto *acl = mock::resolve(mock::word(extra + 8, 8), mock::word(extra + 16, 8));
    const bool data = target == backend.data.physical;
    assert(!mock::owners.count(target));
    if (data) {
        assert(bytes == 0x13f000 && backend.active->sharedPages == backend.layout.table_pages);
        assert(mock::word(extra + 16, 8) == 24 && mock::word(acl, 4) == 10 && mock::word(acl + 4, 4) == 6);
    } else {
        assert(bytes == 4096 && target >= backend.tables.physical && target < backend.tables.physical + backend.layout.table_pages * 4096);
        assert(mock::word(extra + 16, 8) == 48 && mock::word(acl, 4) == 3 && mock::word(acl + 4, 4) == 6);
        assert(mock::word(acl + 24, 4) == 10 && mock::word(acl + 28, 4) == 4);
    }
    mock::assignments++;
    if (mock::scenario == "table-pending" && !data) { values[0] = 2; values[1] = 9; return; }
    if ((mock::scenario == "table-error" && mock::assignments == 2) || (mock::scenario == "data-error" && data)) {
        values[1] = uint64_t(-99);
        return;
    }
    values[1] = 0;
    mock::owners[target] = data ? 10 : 3;
    if (data) {
        assert(mprotect(backend.data.host, backend.data.bytes, PROT_NONE) == 0);
        mock::protectedData = true;
        if (mock::scenario == "domain-stale") mock::store32(mock::smmuAddress(0x80c), 0x80000007);
    }
}

static uint64_t pte(uint64_t address)
{
    uint64_t physical = backend.tables.physical;
    for (unsigned level = backend.layout.start_level; level < 3; level++) {
        const unsigned shift = 39 - level * 9;
        const unsigned width = level == backend.layout.start_level ? backend.config.input_bits - shift : 9;
        const size_t index = (address >> shift) & ((1U << width) - 1);
        const uint64_t descriptor = mock::word(mock::resolve(physical + index * 8, 8), 8);
        if (!(descriptor & 1)) return 0;
        physical = descriptor & UINT64_C(0xfffffffff000);
    }
    return mock::word(mock::resolve(physical + ((address >> 12) & 511) * 8, 8), 8);
}

int main(int count, char **arguments)
{
    assert(count == 2);
    mock::scenario = arguments[1];
    mock::initialize();
    const auto original = mock::smmu;
    FairladyGmuMemoryReport memory = {};
    memory.arenaPhysical = UINT64_C(0x800000000);
    memory.plan.bytes = 32 * 1024 * 1024;
    memory.tablePhysical = UINT64_C(0x880000000);
    FairladyGpuSecureReport report;
    const IOReturn result = FairladyGpuSecurePrepare(memory, &report);
    const bool probeFailure = mock::scenario == "tbu-map-fail" || mock::scenario == "tbu-halt-timeout" ||
        mock::scenario == "tbu-resume-fail" || mock::scenario == "probe-alias" || mock::scenario == "probe-timeout" ||
        mock::scenario == "probe-fault" || mock::scenario == "probe-global" || mock::scenario == "probe-cold-lost" ||
        mock::scenario == "tbu-busy" || mock::scenario == "tbu-unreadable" ||
        mock::scenario == "probe-route-stale" || mock::scenario == "probe-prefault";
    if (probeFailure) {
        assert(result != kIOReturnSuccess && report.phase == 8 && report.result == 10);
        assert(!report.probe.complete && !FairladyGpuSecureReady() && report.quarantined);
        if (mock::scenario == "tbu-map-fail") assert(!mock::translations && report.probe.result == 11);
        else if (mock::scenario == "tbu-busy" || mock::scenario == "tbu-unreadable")
            assert(!mock::translations && !mock::probeWrites && report.probe.result == 4);
        else if (mock::scenario == "probe-route-stale") {
            assert(!mock::translations && !mock::probeWrites && report.probe.result == 2);
            assert(secureRead32(mock::smmuAddress(0x80c)) == UINT32_C(0x80000007));
        }
        else if (mock::scenario == "probe-prefault")
            assert(!mock::translations && !mock::probeWrites && report.probe.result == 3);
        else if (mock::scenario == "tbu-halt-timeout") assert(!mock::translations && report.probe.result == 5 && report.probe.restored);
        else if (mock::scenario == "tbu-resume-fail") assert(report.probe.tested == 319 && report.probe.result == 9 && !report.probe.restored);
        else {
            assert(mock::translations == 1 && report.probe.restored);
            assert(report.probe.result == (mock::scenario == "probe-alias" ? 8U :
                mock::scenario == "probe-cold-lost" ? 6U : mock::scenario == "probe-global" ? 10U : 7U));
        }
    }
    const bool success = mock::scenario == "ok" || mock::scenario == "zero-handle";
    assert((result == kIOReturnSuccess) == success);
    assert(mock::sleeps == 0);
    if (success) {
        assert(report.probe.complete && report.probe.restored && report.probe.tested == 319 && mock::translations == 319);
        assert(mock::word(mock::tbu.data() + 0x410, 8) == 0x200 && !mock::word(mock::tbu.data() + 0x448, 8));
        for (unsigned index = 0; index < 3; index++) assert(mock::word(mock::tbu.data() + 0x430 + index * 8, 8) == 0x500 + index);
        assert(backend.config.input_bits == 39 && backend.layout.start_level == 1);
        assert(report.phase == 8 && report.tablePages == 3 && report.sharedPages == 3 && report.dataPages == 319);
        assert(report.bridge.registered && report.domain.active && report.domain.bank == 2 && report.domain.slot == 3);
        assert(report.cm3Reset == 1 && report.gxPower == 1 && mock::assignments == 4 && mock::protectedData);
        assert(mock::publishes == 7);
        assert(!report.quarantined && report.domain.fsr == 0x400);
        assert(report.bridge.handle == (mock::scenario == "zero-handle" ? 0 : 0x12345));
        for (unsigned index = 0; index < 319; index++) {
            const uint64_t descriptor = pte(fairlady_gpu_secure::cswAddress + index * 4096);
            assert((descriptor & UINT64_C(0x0000fffffffff000)) == backend.data.physical + index * 4096);
            assert((descriptor & ~UINT64_C(0x0000fffffffff000)) == UINT64_C(0x0060000000000f03));
        }
        assert(!pte(fairlady_gpu_secure::cswAddress + dataBytes));
        assert(!pte(UINT64_C(0x100000000)));
        assert(fairlady_gpu_secure::trustedRange(fairlady_gpu_secure::cswAddress, dataBytes));
    } else if (!probeFailure) {
        assert(report.result && !report.domain.active);
        if (mock::scenario == "table-error") assert(report.sharedPages == 1 && backend.tableRegions[1].owner == fairlady_gpu_secure::Owner::Unknown);
        if (mock::scenario == "data-error") assert(report.sharedPages == 3 && backend.dataRegion.owner == fairlady_gpu_secure::Owner::Unknown);
        if (mock::scenario == "table-pending") assert(backend.workspace->retained && report.transfer.metadataRetained);
        if (report.phase <= 3) assert(!mock::smcs);
        if (report.phase <= 6 || mock::scenario == "domain-stale") assert(!mock::writes);
        if (mock::scenario == "tlb-timeout") assert(mock::polls == 1000);
    }
    for (unsigned index = 0; index < 3; index++) {
        assert(!memcmp(original.data() + 0x800 + index * 4, mock::smmu.data() + 0x800 + index * 4, 4));
        assert(!memcmp(original.data() + 0xc00 + index * 4, mock::smmu.data() + 0xc00 + index * 4, 4));
    }
    if (success) {
        mock::store32(mock::gmuAddress(0x1f800 * 4 - 0x37000), 0);
        assert(FairladyGpuSecureReady());
        FairladyGmuMemRequest request = {0, 0x1007, 5, 0, 18, 0, 0x13f000, 0};
        const unsigned before = mock::smcs;
        assert(FairladyGpuSecureAllocate(&request) == 0);
        assert(request.gpuAddress == fairlady_gpu_secure::cswAddress && request.hostHandle == 18 && !request.gmuAddress);
        assert(FairladyGpuSecureBindings() == 1 && report.csw.bound == 1);
        assert(FairladyGpuSecureAllocate(&request) == 0 && mock::smcs == before);
        for (unsigned invalid = 0; invalid < 9; invalid++) {
            FairladyGmuMemRequest changed = request;
            if (invalid == 0) changed.flags ^= 4;
            if (invalid == 1) changed.kind = 4;
            if (invalid == 2) changed.size += 4096;
            if (invalid == 3) changed.gmuHandle++;
            if (invalid == 4) changed.gmuAddress = 4096;
            if (invalid == 5) changed.gpuAddress += 4096;
            if (invalid == 6) changed.align = 12;
            if (invalid == 7) changed.align = 14 << 8;
            if (invalid == 8) changed.hostHandle++;
            assert(FairladyGpuSecureAllocate(&changed) != 0);
            assert(mock::smcs == before && report.csw.handle == 18 && report.csw.bound == 1);
        }
        const size_t offsets[] = {34 * 4096, 0x1008, 0x1808, 34 * 4096 + 4,
            34 * 4096 + 0x10, 34 * 4096 + 0x30, 34 * 4096 + 0x20,
            34 * 4096 + 0x28, 34 * 4096 + 0x38, 34 * 4096 + 0x3c, 0x80c, 0xc0c};
        for (size_t offset : offsets) {
            const uintptr_t address = mock::smmuAddress(offset);
            const uint32_t original = secureRead32(address);
            mock::store32(address, original ^ 1);
            assert(!FairladyGpuSecureReady() && FairladyGpuSecureAllocate(&request) == 118);
            mock::store32(address, original);
            assert(FairladyGpuSecureReady());
        }
        mock::store32(mock::smmuAddress(34 * 4096 + 0x58), 0x408);
        assert(!FairladyGpuSecureReady() && FairladyGpuSecureAllocate(&request) == 118);
        mock::store32(mock::smmuAddress(34 * 4096 + 0x58), 0x400);
        mock::store32(mock::smmuAddress(0x48), 1);
        assert(!FairladyGpuSecureReady());
        mock::store32(mock::smmuAddress(0x48), 0);
        assert(FairladyGpuSecureReady() && mock::smcs == before);
    }
    const unsigned allocations = mock::allocations, smcs = mock::smcs;
    if (mock::probeWrites) assert(mock::smmuBeforeProbe == mock::writes);
    FairladyGpuSecureReport repeated = {};
    assert(FairladyGpuSecurePrepare(memory, &repeated) == kIOReturnNotReady);
    assert(allocations == mock::allocations && smcs == mock::smcs);
    printf("PASS: actual backend %s phase=%u result=%u pages=%u/%u SCM=%u writes=%u\n", arguments[1], report.phase,
        report.result, report.sharedPages, report.tablePages, mock::smcs, mock::writes);
    if (mock::protectedData) assert(mprotect(backend.data.host, backend.data.bytes, PROT_READ | PROT_WRITE) == 0);
    for (auto *buffer : mock::buffers) { free(buffer->host); delete buffer; }
    for (auto *mapping : mock::maps) delete mapping;
}
