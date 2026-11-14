#include "GpuSecureMemory.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include "GmuMemoryAccess.h"
#include "GpuSecurePlatform.h"

namespace {
using namespace fairlady_gpu_secure;
constexpr size_t dataBytes = 0x13f000;
constexpr size_t tableCapacity = 32;
constexpr uint64_t secureAddress = cswAddress;

struct Buffer {
    IOBufferMemoryDescriptor *memory = nullptr;
    uint8_t *host = nullptr;
    uint64_t physical = 0;
    size_t bytes = 0;
    bool initialized = false;

    bool allocate(size_t requested)
    {
        if (memory || !requested || (requested & 4095U)) return false;
        const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
            static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
            static_cast<IOOptionBits>(kIOMemoryMapperNone);
        memory = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, requested, 4096);
        if (!memory || memory->prepare() != kIOReturnSuccess) return false;
        IOByteCount contiguous = 0;
        physical = memory->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
        host = static_cast<uint8_t *>(memory->getBytesNoCopy());
        if (!host || !physicalRange(physical, requested, 4096) || contiguous < requested ||
            (reinterpret_cast<uintptr_t>(host) & 4095U)) return false;
        bytes = requested;
        bzero(host, bytes);
        initialized = true;
        return true;
    }
};

struct Window {
    IOMemoryMap *mapping = nullptr;
    uintptr_t base = 0;
    bool map(uint64_t physical, size_t bytes)
    {
        IODeviceMemory *memory = IODeviceMemory::withRange(physical, bytes);
        if (!memory) return false;
        mapping = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
        memory->release();
        base = mapping ? uintptr_t(mapping->getVirtualAddress()) : 0;
        return base != 0;
    }
    uint32_t read32(size_t offset)
    {
        return secureRead32(base + offset);
    }
    uint64_t read64(size_t offset)
    {
        return secureRead64(base + offset);
    }
    void write32(size_t offset, uint32_t value)
    {
        secureWrite32(base + offset, value);
    }
    void write64(size_t offset, uint64_t value)
    {
        secureWrite64(base + offset, value);
    }
};

struct Backend {
    Buffer data, tables, metadata;
    Window gmu, smmu, tbu;
    Region dataRegion = {};
    Region tableRegions[tableCapacity] = {};
    Workspace *workspace = nullptr;
    ArmSmmu4KConfig config = {};
    ArmSmmu4KResult layout = {};
    FairladyGpuSecureReport *active = nullptr;
    bool prepared = false, bridgeReady = false;
    unsigned checkpointPhase = 0;

    bool coldOwnedMemory()
    {
        if (!gmu.base || !active) return false;
        active->cm3Reset = gmu.read32(0x1f800 * 4 - 0x37000);
        active->gxPower = gmu.read32(gpuGfxPowerClockStatus * 4 - 0x37000);
        return active->cm3Reset == 1 && gpuGxCollapsed(active->gxPower);
    }
    bool ownsIsolatedRegion(const Region &region)
    {
        if (!prepared || !data.initialized || !tables.initialized || !metadata.initialized) return false;
        if (&region == &dataRegion) return region.physical == data.physical && region.bytes == data.bytes;
        for (unsigned index = 0; index < layout.table_pages; index++)
            if (&region == &tableRegions[index])
                return region.physical == tables.physical + index * 4096 && region.bytes == 4096;
        return false;
    }
    bool dmaQuiescent(const Region &) { return prepared && !active->domain.writes && coldOwnedMemory(); }
    bool publishMetadata(const Packet &packet, uint64_t physical)
    {
        if (!bridgeReady || !workspace || physical != metadata.physical ||
            reinterpret_cast<const void *>(&packet) != metadata.host || workspace->retained) return false;
        securePublish(&packet, sizeof(packet));
        return true;
    }
    bool secureBackingReady()
    {
        if (!prepared || !bridgeReady || !layout.table_pages ||
            layout.table_pages > tableCapacity || dataRegion.owner != Owner::Pixel ||
            !workspace || workspace->retained) return false;
        for (unsigned index = 0; index < layout.table_pages; index++)
            if (tableRegions[index].owner != Owner::SharedTable) return false;
        return true;
    }
    void smc(uint64_t values[8])
    {
        if (checkpointPhase != active->phase) {
            checkpointPhase = active->phase;
            gpuCheckpoint(40 + active->phase, 3, uint32_t(values[0]), values[2]);
        }
        secureSmc64(values);
    }
    void delayMilliseconds(unsigned milliseconds) { IOSleep(milliseconds); }
    void delay() { IODelay(1); }
    uint32_t read32(size_t offset) { return smmu.read32(offset); }
    uint64_t read64(size_t offset) { return smmu.read64(offset); }
    void write32(size_t offset, uint32_t value) { smmu.write32(offset, value); }
    void write64(size_t offset, uint64_t value) { smmu.write64(offset, value); }
    uint64_t tbuRead64(size_t offset) { return tbu.read64(offset); }
    void tbuWrite64(size_t offset, uint64_t value) { tbu.write64(offset, value); }
};

static Backend backend;
static unsigned attempted;
}

IOReturn FairladyGpuSecurePrepare(const FairladyGmuMemoryReport &memory, FairladyGpuSecureReport *report)
{
    if (!report) return kIOReturnBadArgument;
    if (__atomic_exchange_n(&attempted, 1U, __ATOMIC_ACQ_REL)) return kIOReturnNotReady;
    *report = {};
    report->status = kIOReturnNotReady;
    backend.active = report;
    auto fail = [&](unsigned result, IOReturn status) {
        report->result = result;
        report->quarantined = backend.bridgeReady || report->bridge.uncertain || report->transfer.ownershipAttempted;
        return report->status = status;
    };
    report->phase = 1;
    if (!FairladyGmuServicesReady(memory) || !backend.gmu.map(kGmuWindowBase, kGmuWindowBytes) ||
        !backend.smmu.map(0x03da0000, 0x40000) || !backend.coldOwnedMemory())
        return fail(1, kIOReturnNotReady);
    report->phase = 2;
    if (!backend.data.allocate(dataBytes) || !backend.tables.allocate(tableCapacity * 4096) ||
        !backend.metadata.allocate(4096)) return fail(2, kIOReturnNoMemory);
    const Buffer *buffers[] = {&backend.data, &backend.tables, &backend.metadata};
    for (unsigned index = 0; index < 3; index++) {
        const auto &buffer = *buffers[index];
        if (overlaps(buffer.physical, buffer.bytes, memory.arenaPhysical, memory.plan.bytes) ||
            overlaps(buffer.physical, buffer.bytes, memory.tablePhysical, gmuServiceTablePages * 4096))
            return fail(3, kIOReturnBadArgument);
        for (unsigned other = 0; other < index; other++)
            if (overlaps(buffer.physical, buffer.bytes, buffers[other]->physical, buffers[other]->bytes))
                return fail(3, kIOReturnBadArgument);
    }
    report->dataPhysical = backend.data.physical;
    report->tablePhysical = backend.tables.physical;
    report->metadataPhysical = backend.metadata.physical;
    report->dataPages = dataBytes / 4096;
    backend.workspace = reinterpret_cast<Workspace *>(backend.metadata.host);
    static_assert(sizeof(Workspace) <= 4096 && offsetof(Workspace, packet) == 0, "Metadata workspace fits owned page");
    backend.workspace->physical = backend.metadata.physical;
    backend.config = {gmuGpuInputBits(backend.smmu.read32(0x28)), 36, backend.tables.physical, dataBytes / 4096};
    const ArmSmmu4KRange range = {secureAddress, backend.data.physical, dataBytes,
        ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged, 0, 3};
    if (backend.config.input_bits <= 32 ||
        ArmSmmu4KBuild(&backend.config, &range, 1, reinterpret_cast<uint64_t *>(backend.tables.host),
            tableCapacity, &backend.layout) != ArmSmmu4KSuccess)
        return fail(4, kIOReturnBadArgument);
    report->tablePages = unsigned(backend.layout.table_pages);
    backend.dataRegion = {backend.data.physical, dataBytes, Purpose::ContextRecord, Owner::Hlos};
    for (unsigned index = 0; index < report->tablePages; index++)
        backend.tableRegions[index] = {backend.tables.physical + index * 4096, 4096, Purpose::PageTable, Owner::Hlos};
    securePublish(backend.data.host, backend.data.bytes);
    securePublish(backend.tables.host, backend.layout.table_pages * 4096);
    securePublish(backend.metadata.host, backend.metadata.bytes);
    report->zeroed = 1;
    backend.prepared = true;
    report->phase = 3;
    if (!planDomain(backend, backend.config, backend.layout, report->domain)) return fail(5, kIOReturnNotReady);
    report->phase = 4;
    if (!registerBridge(backend, backend.metadata.physical, backend.metadata.bytes, report->bridge))
        return fail(6, kIOReturnNotReady);
    backend.bridgeReady = true;
    report->phase = 5;
    for (unsigned index = 0; index < report->tablePages; index++) {
        if (transfer(backend, backend.tableRegions[index], false, *backend.workspace, report->transfer) != Result::Success)
            return fail(7, kIOReturnNotReady);
        report->sharedPages++;
    }
    report->phase = 6;
    if (transfer(backend, backend.dataRegion, false, *backend.workspace, report->transfer) != Result::Success)
        return fail(8, kIOReturnNotReady);
    report->phase = 7;
    gpuCheckpoint(47);
    if (!attachDomain(backend, backend.config, backend.layout, report->domain)) return fail(9, kIOReturnNotReady);
    report->phase = 8;
    gpuCheckpoint(48);
    if (!backend.tbu.map(0x03de8000, 0x1000)) {
        report->probe.phase = 1; report->probe.result = 11;
        return fail(10, kIOReturnNotReady);
    }
    if (!probeDomain(backend, report->domain, backend.data.physical, secureAddress, dataBytes, report->probe))
        return fail(10, kIOReturnNotReady);
    return report->status = kIOReturnSuccess;
}


bool FairladyGpuSecureReady()
{
    if (!backend.active || backend.active->status || backend.active->phase != 8 || !backend.secureBackingReady())
        return false;
    if (!backend.active->probe.complete || !backend.active->probe.restored ||
        backend.active->probe.tested != dataBytes / 4096) return false;
    auto &domain = backend.active->domain;
    if (!domain.active || domain.phase != 5 || domain.result) return false;
    const auto &image = domain.image;
    const size_t context = domain.context, stride = domain.stride;
    domain.fsr = backend.read32(context + 0x58);
    domain.gfSR = backend.read32(0x48);
    return !(domain.fsr & UINT32_C(0xc00001fe)) && !domain.gfSR &&
        !((backend.read32(context) ^ image.sctlr) & ~0x1000U) &&
        backend.read32(stride + domain.bank * 4) == image.cbar &&
        backend.read32(stride + 0x800 + domain.bank * 4) == image.cba2r &&
        backend.read32(context + 4) == 0x32b &&
        !((backend.read32(context + 0x10) ^ image.tcr2) & ~0x60U) &&
        backend.read32(context + 0x30) == image.tcr &&
        backend.read64(context + 0x20) == image.ttbr0 && backend.read64(context + 0x28) == image.ttbr1 &&
        backend.read32(context + 0x38) == image.mair0 && backend.read32(context + 0x3c) == image.mair1 &&
        backend.read32(0x800 + domain.slot * 4) == UINT32_C(0x80000002) &&
        backend.read32(0xc00 + domain.slot * 4) == gpuSmmuRoute(domain.bank);
}

int FairladyGpuSecureAllocate(FairladyGmuMemRequest *request)
{
    if (!request) return 89;
    if (!FairladyGpuSecureReady()) return 118;
    return fairlady_gpu_secure::bindCsw(backend.active->csw, *request, true, secureAddress, uint32_t(dataBytes));
}

unsigned FairladyGpuSecureBindings()
{
    return backend.active ? backend.active->csw.bound : 0;
}
