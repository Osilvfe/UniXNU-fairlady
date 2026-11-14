#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "PersistOverlay.h"

static uint32_t rootCrc32(const uint8_t *data, size_t bytes)
{
    return persist::crc32(data, bytes);
}

#include "StoreScan.h"

struct Operations {
    unsigned scenario;
    unsigned checks = 0;
    unsigned opens = 0;
    unsigned reads = 0;
    unsigned pauses = 0;
    uint64_t next = 0;

    unsigned gpt() {
        checks++;
        return scenario == 1 && checks == 1 ? 3 : scenario == 5 && checks == 2 ? 5 : 0;
    }
    bool open(uint64_t blocks, uint64_t *first) {
        opens++;
        assert(blocks == fairlady_store::window_blocks);
        if (scenario == 2) return false;
        *first = 1000 + 0x1000000 - fairlady_store::reserve_blocks - blocks;
        if (scenario == 6) (*first)++;
        return true;
    }
    bool expired() { return scenario == 9 || (scenario == 10 && reads == 3); }
    void pause() { pauses++; }
    bool read(uint64_t relative, uint32_t blocks, void *data) {
        assert(relative == next && blocks && blocks <= fairlady_store::scan_batch_blocks);
        assert(blocks <= fairlady_store::window_blocks - relative);
        reads++;
        if ((scenario == 3 && reads == 1) || (scenario == 4 && reads == 2) ||
            (scenario == 11 && relative == 8192)) return false;
        memset(data, 0, blocks * 4096);
        if (scenario == 7 && !relative) memcpy(data, "SHNGDATA", 8);
        if (scenario == 8) {
            for (uint64_t target : {0ULL, 31ULL, 32ULL, 8193ULL})
                if (target >= relative && target - relative < blocks)
                    static_cast<uint8_t *>(data)[(target - relative) * 4096 + 4095] = 0x5a;
        }
        if (scenario == 12 || scenario == 13) {
            uint64_t target = scenario == 12 ? 2049 : 8193;
            if (target >= relative && target - relative < blocks)
                static_cast<uint8_t *>(data)[(target - relative) * 4096] = 0x5a;
        }
        next += blocks;
        return true;
    }
};

struct RootLayout { bool dedicatedUnixnu; uint64_t userdataFirst, userdataLast, imageBytes; };
using wait_result_t = int;
using thread_t = void *;
using Worker = void (*)(void *, wait_result_t);
static Worker pending;
static void *pending_context;
static unsigned allocation_calls, allocations, releases, starts, deallocations;
static unsigned failure;
static uint64_t ticks;
static Operations runtime_operations = {};
constexpr unsigned kSecondScale = 1;
constexpr unsigned KERN_SUCCESS = 0;

static void *IOMalloc(size_t bytes) {
    allocation_calls++;
    if ((failure == 1 && allocation_calls == 1) || (failure == 3 && allocation_calls == 2)) return nullptr;
    allocations++;
    return malloc(bytes);
}
static void IOFree(void *memory, size_t bytes) { assert(memory && bytes); releases++; free(memory); }
static unsigned kernel_thread_start(Worker worker, void *context, thread_t *thread) {
    starts++;
    if (failure == 2) return 1;
    pending = worker;
    pending_context = context;
    *thread = reinterpret_cast<void *>(1);
    return KERN_SUCCESS;
}
static void thread_deallocate(thread_t thread) { assert(thread == reinterpret_cast<void *>(1)); deallocations++; }
static uint64_t mach_absolute_time() { return ticks; }
static void clock_interval_to_deadline(unsigned seconds, unsigned scale, uint64_t *deadline) {
    assert(seconds == 60 && scale == kSecondScale);
    *deadline = ticks + 60000;
}
static void IOSleep(unsigned milliseconds) { assert(milliseconds == 1); ticks++; }
static unsigned native_ufs_store_gpt_check() { return runtime_operations.gpt(); }
static int native_ufs_store_open(uint64_t blocks, uint64_t *first, const char **reason) {
    assert(!reason);
    return runtime_operations.open(blocks, first);
}
static int native_ufs_store_read(uint64_t relative, uint32_t blocks, void *data) {
    return runtime_operations.read(relative, blocks, data);
}
static unsigned storeMode() { return 1; }
static uint64_t reserveBlocks() { return fairlady_store::reserve_blocks; }

#define XNU_FAIRLADY_STORE_SCAN 1
#include "StoreProbeImpl.h"

int main()
{
    uint8_t *scratch = static_cast<uint8_t *>(malloc(fairlady_store::scan_buffer_bytes));
    assert(scratch);
    const unsigned states[] = {2, 5, 6, 7, 7, 9, 6, 2, 2, 8, 8, 7, 2, 2};
    for (unsigned scenario = 0; scenario < 14; scenario++) {
        FairladyStoreProbeState result = {};
        result.gpt_after = 0xff;
        Operations operations = {scenario};
        fairlady_store::scan(operations, result, scratch, true, 1000, 1000 + 0x1000000 - 1,
                            fairlady_store::image_bytes, 1, 1024);
        assert(result.state == states[scenario]);
        assert(result.checked_blocks == operations.next && operations.reads <= 257);
        if (result.state == 2 || result.state == 9) {
            assert(result.checked_blocks == 8194 && result.scan_complete && operations.reads == 257);
            assert(operations.checks == 2 && operations.pauses == 256);
            assert(result.nonzero_blocks == (scenario == 7 || scenario >= 12 ? 1 : scenario == 8 ? 4 : 0));
            assert(result.first_nonzero == (scenario == 12 ? 2049U : scenario == 13 ? 8193U : 0U));
        } else {
            assert(!result.scan_complete && result.gpt_after == 0xff);
        }
        if (scenario == 4) assert(result.checked_blocks == 32);
        if (scenario == 10) assert(result.checked_blocks == 96);
        if (scenario == 11) assert(result.checked_blocks == 8192);
    }
    for (unsigned mode : {0U, 2U, 99U}) {
        FairladyStoreProbeState result = {};
        Operations operations = {};
        fairlady_store::scan(operations, result, scratch, true, 1000, 1000 + 0x1000000 - 1,
                            fairlady_store::image_bytes, mode, 1024);
        assert(result.state == 3 && !operations.checks && !operations.reads);
    }
    free(scratch);
    for (failure = 0; failure < 4; failure++) {
        fairlady_store_probe = {};
        allocation_calls = allocations = releases = starts = deallocations = 0;
        runtime_operations = {};
        pending = nullptr;
        pending_context = nullptr;
        ticks = 0;
        RootLayout layout = {true, 1000, 1000 + 0x1000000 - 1, fairlady_store::image_bytes};
        fairlady_store_probe_run(&layout);
        assert(!runtime_operations.reads && !runtime_operations.opens);
        if (failure == 1) {
            assert(fairlady_store_probe.state == 3 && !starts);
        } else if (failure == 2) {
            assert(fairlady_store_probe.state == 10 && !pending);
        } else {
            assert(fairlady_store_probe.state == 1 && pending && starts == 1 && deallocations == 1);
            layout = {};
            fairlady_store_probe_run(&layout);
            assert(starts == 1);
            pending(pending_context, 0);
            assert(fairlady_store_probe.state == (failure == 3 ? 3U : 2U));
            if (!failure) assert(fairlady_store_probe.checked_blocks == 8194 && !fairlady_store_probe.nonzero_blocks);
        }
        assert(allocations == releases);
    }
    puts("PASS: complete read-only window scan, batch bounds, all zero/nonzero classification, partial failures, deadline, no startup I/O, detached context, single dispatch and balanced worker resources");
}
