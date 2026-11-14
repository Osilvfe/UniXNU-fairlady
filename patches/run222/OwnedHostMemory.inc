#include <cstdlib>
struct HostOwnedDescriptor {
    uint32_t *host;
    uint64_t bytes, physical;
    bool prepared;
};
static unsigned ownedCreates, ownedReleases, ownedMaps, ownedUnmaps, ownedFault;
static uint64_t nextOwnedPhysical = UINT64_C(0x600000000);
struct OwnedPort {
    void *create(uint64_t bytes)
    {
        if (ownedFault == 1) return nullptr;
        auto *descriptor = new HostOwnedDescriptor{};
        descriptor->host = static_cast<uint32_t *>(std::aligned_alloc(4096, bytes));
        assert(descriptor->host);
        descriptor->bytes = bytes; descriptor->physical = nextOwnedPhysical;
        nextOwnedPhysical += 0x800000;
        ownedCreates++;
        return descriptor;
    }
    bool prepare(void *value)
    {
        auto *descriptor = static_cast<HostOwnedDescriptor *>(value);
        if (ownedFault == 2) return false;
        assert(!descriptor->prepared); descriptor->prepared = true; return true;
    }
    bool complete(void *value)
    {
        auto *descriptor = static_cast<HostOwnedDescriptor *>(value);
        if (ownedFault == 5) return false;
        assert(descriptor->prepared); descriptor->prepared = false; return true;
    }
    void release(void *value)
    {
        auto *descriptor = static_cast<HostOwnedDescriptor *>(value);
        assert(!descriptor->prepared);
        std::free(descriptor->host); delete descriptor; ownedReleases++;
    }
    bool describe(FairladyGpuOwnedBuffer &state)
    {
        const auto *descriptor = static_cast<HostOwnedDescriptor *>(state.descriptor);
        state.host = descriptor->host; state.physical = descriptor->physical;
        if (ownedFault == 3) state.physical = UINT64_C(1) << 36;
        return descriptor->bytes == state.bytes;
    }
    bool verify(const FairladyGpuOwnedBuffer &) { return ownedFault != 4; }
    void barrier() {}
    void *map(void *value, uint64_t *address)
    {
        if (ownedFault == 6) return nullptr;
        auto *descriptor = static_cast<HostOwnedDescriptor *>(value);
        assert(descriptor->prepared);
        *address = uintptr_t(descriptor->host); ownedMaps++; return descriptor;
    }
    void unmap(void *) { ownedUnmaps++; }
};

