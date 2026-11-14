#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "StrictOverlay.h"
#include "DirectDisk.h"

struct Medium {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(fairlady_data::window_blocks * persist::kBlock);
    bool enabled = false;
    unsigned reads = 0, writes = 0, syncs = 0, enables = 0;
    unsigned fail_read = ~0U, fail_write = ~0U, fail_sync = ~0U;
    unsigned gpt_status = 0;
    bool read(uint64_t relative, uint32_t count, void *target) {
        assert(count && relative < fairlady_data::window_blocks && count <= fairlady_data::window_blocks - relative);
        if (reads++ == fail_read) return false;
        memcpy(target, bytes.data() + relative * persist::kBlock, uint64_t(count) * persist::kBlock);
        return true;
    }
    bool write(uint64_t relative, uint32_t count, const void *source) {
        assert(enabled && count && relative < fairlady_data::window_blocks && count <= fairlady_data::window_blocks - relative);
        if (writes++ == fail_write) return false;
        memcpy(bytes.data() + relative * persist::kBlock, source, uint64_t(count) * persist::kBlock);
        return true;
    }
    bool sync() { return syncs++ != fail_sync; }
    unsigned gpt() { return gpt_status; }
    bool enable() { assert(!enabled); enables++; enabled = true; return true; }
};

struct Buffer {
    std::vector<uint8_t> &bytes;
    uint64_t read(uint64_t offset, void *target, uint64_t count) {
        memcpy(target, bytes.data() + offset, count); return count;
    }
    uint64_t copy(uint64_t offset, const void *source, uint64_t count) {
        memcpy(bytes.data() + offset, source, count); return count;
    }
};

int main()
{
    using namespace fairlady_data;
    assert(plan(true, partition_first, partition_last, root_bytes, reserve_blocks, window_blocks));
    assert(!plan(false, partition_first, partition_last, root_bytes, reserve_blocks, window_blocks));
    assert(!plan(true, partition_first + 1, partition_last + 1, root_bytes, reserve_blocks, window_blocks));
    assert(!plan(true, partition_first, partition_last, root_bytes + 4096, reserve_blocks, window_blocks));
    assert(!plan(true, partition_first, partition_last, root_bytes, reserve_blocks + 1, window_blocks));
    assert(!plan(true, partition_first, partition_last, root_bytes, reserve_blocks, window_blocks - 1));
    uint8_t digest[32] = {19};
    std::vector<uint8_t> bitmap(persist::bitmapBlocks(pages) * persist::kBlock), scratch(32 * persist::kBlock);
    for (unsigned scenario = 0; scenario < 9; scenario++) {
        Medium medium;
        if (scenario == 0) medium.bytes.back() = 1;
        if (scenario == 1) memcpy(medium.bytes.data(), "foreign", 7);
        if (scenario >= 2 && scenario <= 5) {
            persist::encodeHeader(medium.bytes.data(), pages, digest, 1);
            if (scenario == 2) medium.bytes[60] ^= 1;
            if (scenario == 3) {
                uint8_t different[32] = {};
                persist::encodeHeader(medium.bytes.data(), pages, different, 1);
            }
            if (scenario == 4) medium.bytes[100] = 1;
            if (scenario == 5) medium.bytes[persist::kBlock + pages / 8] = 1;
        }
        if (scenario == 6) medium.fail_read = 40;
        if (scenario == 7) medium.gpt_status = 3;
        persist::Overlay overlay;
        unsigned stage_pages = scenario == 8 ? 1 : 32;
        assert(fairlady_data::open(medium, overlay, pages, digest, bitmap.data(), scratch.data(), stage_pages) == persist::Open::Failed);
        assert(!overlay.active && !medium.writes && !medium.enables && !medium.enabled);
    }
    for (unsigned fault = 0; fault < 4; fault++) {
        Medium medium;
        if (fault < 2) medium.fail_write = fault;
        else medium.fail_sync = fault - 2;
        persist::Overlay overlay;
        assert(fairlady_data::open(medium, overlay, pages, digest, bitmap.data(), scratch.data(), 32) == persist::Open::Failed);
        assert(!overlay.active);
    }
    Medium medium;
    persist::Overlay overlay;
    assert(fairlady_data::open(medium, overlay, pages, digest, bitmap.data(), scratch.data(), 32) == persist::Open::Fresh);
    assert(medium.enables == 1 && medium.writes == 2 && medium.syncs == 2 && overlay.generation == 1);
    std::vector<uint8_t> seed(pages * persist::kBlock), io(256 * 1024);
    srand(90);
    for (size_t index = 0; index < seed.size(); index++) seed[index] = uint8_t(rand());
    std::vector<uint8_t> oracle = seed, original = seed;
    DenseSeed dense = {seed.data(), seed.size()};
    Buffer buffer = {io};
    for (unsigned operation = 0; operation < 4000; operation++) {
        uint64_t count = 1 + unsigned(rand()) % io.size();
        uint64_t offset = unsigned(rand()) % (seed.size() - count);
        bool write = operation % 3 != 0, error = false;
        if (write) for (uint64_t index = 0; index < count; index++) io[index] = uint8_t(rand());
        assert(directDiskIO(dense, overlay, medium, scratch.data(), 32, write, offset, count, buffer, &error) == count && !error);
        if (write) memcpy(oracle.data() + offset, io.data(), count);
        else assert(!memcmp(oracle.data() + offset, io.data(), count));
    }
    assert(seed == original);
    medium.enabled = false;
    unsigned old_writes = medium.writes;
    persist::Overlay resumed;
    std::vector<uint8_t> restored_bitmap(bitmap.size());
    assert(fairlady_data::open(medium, resumed, pages, digest, restored_bitmap.data(), scratch.data(), 32) == persist::Open::Resumed);
    assert(medium.writes == old_writes && resumed.generation == 1 && resumed.present == overlay.present);
    for (uint64_t offset = 0; offset < seed.size();) {
        uint64_t count = seed.size() - offset;
        if (count > io.size()) count = io.size();
        bool error = false;
        assert(directDiskIO(dense, resumed, medium, scratch.data(), 32, false, offset, count, buffer, &error) == count && !error);
        assert(!memcmp(oracle.data() + offset, io.data(), count));
        offset += count;
    }
    bool error = false;
    medium.fail_write = medium.writes;
    assert(directDiskIO(dense, resumed, medium, scratch.data(), 32, true, 0, 4096, buffer, &error) == 0 && error);
    puts("PASS strict refusal/no-write, blank fresh format, store failures, immutable dense seed, 4000 random I/O, full reopen oracle");
}
