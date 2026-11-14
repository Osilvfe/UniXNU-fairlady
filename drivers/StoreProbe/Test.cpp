#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include "PersistOverlay.h"

static uint32_t rootCrc32(const uint8_t *data, size_t bytes)
{
    return persist::crc32(data, bytes);
}

#include "StoreProbe.h"

struct Operations {
    unsigned scenario;
    unsigned checks = 0;
    unsigned opens = 0;
    unsigned reads = 0;

    unsigned gpt() {
        checks++;
        return scenario == 1 && checks == 1 ? 3 : scenario == 5 && checks == 2 ? 5 : 0;
    }

    bool open(uint64_t blocks, uint64_t *first) {
        opens++;
        assert(blocks == fairlady_store::window_blocks);
        if (scenario == 2) return false;
        if (scenario == 6) (*first)++;
        return true;
    }

    bool read(uint64_t relative, uint32_t blocks, void *data) {
        assert(blocks == 1 && reads < 2);
        assert(relative == (reads ? fairlady_store::window_blocks - 1 : 0));
        reads++;
        if (scenario == 3 && reads == 1) return false;
        if (scenario == 4 && reads == 2) return false;
        memset(data, 0, 4096);
        if (scenario == 7 && reads == 1) memcpy(data, "SHNGDATA", 8);
        if (scenario == 8) memset(data, 0xa5, 4096);
        return true;
    }
};

int main()
{
    constexpr uint64_t first = 1000;
    constexpr uint64_t last = first + 0x1000000 - 1;
    uint64_t window = 0;
    assert(fairlady_store::plan(true, first, last, fairlady_store::image_bytes, &window));
    assert(window >= first + (fairlady_store::image_bytes + 4095) / 4096 + 1024);
    assert(window + fairlady_store::window_blocks + fairlady_store::reserve_blocks == last + 1);
    for (unsigned scenario = 0; scenario < 9; scenario++) {
        FairladyStoreProbeState result = {};
        uint8_t scratch[4096];
        Operations operations = {scenario};
        fairlady_store::inspect(operations, result, scratch, true, first, last,
                               fairlady_store::image_bytes, 1, 1024);
        const unsigned states[] = {2, 5, 6, 7, 8, 9, 6, 2, 2};
        assert(result.state == states[scenario]);
        assert(operations.reads <= 2 && operations.checks <= 2 && operations.opens <= 1);
        if (result.state == 2) {
            assert(result.header_kind == (scenario == 7 ? 2 : scenario == 8 ? 3 : 1));
            assert(result.tail_zero == (scenario != 8));
            assert(result.gpt_before == 0 && result.gpt_after == 0);
        }
    }
    for (unsigned mode : {0U, 2U, 3U, std::numeric_limits<unsigned>::max()}) {
        FairladyStoreProbeState result = {};
        Operations operations = {0};
        uint8_t scratch[4096];
        fairlady_store::inspect(operations, result, scratch, true, first, last,
                               fairlady_store::image_bytes, mode, 1024);
        assert(result.state == 3 && !operations.checks && !operations.opens && !operations.reads);
    }
    for (unsigned scenario = 0; scenario < 7; scenario++) {
        FairladyStoreProbeState result = {};
        Operations operations = {0};
        uint8_t scratch[4096];
        fairlady_store::inspect(operations, result, scenario == 5 ? nullptr : scratch,
                               scenario != 0, scenario == 1 ? last + 1 : first,
                               scenario == 2 ? last - 1 : scenario == 3 ? UINT64_MAX : last,
                               scenario == 4 ? fairlady_store::image_bytes + 4096 : fairlady_store::image_bytes,
                               1, scenario == 6 ? 0 : 1024);
        assert(result.state == (scenario >= 5 ? 3 : 4));
        assert(!operations.checks && !operations.opens && !operations.reads);
    }
    puts("PASS: actual read-only store inspector, bounds, configuration, GPT changes, two-read budget, allocation/read/open failures and foreign headers");
}
