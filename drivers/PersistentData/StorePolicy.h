#pragma once
#include <stdint.h>

namespace fairlady_data {
constexpr uint64_t pages = 8192;
constexpr uint64_t window_blocks = 8194;
constexpr uint64_t window_first = 0x762bafe;
constexpr uint64_t partition_first = 0x666db00;
constexpr uint64_t partition_last = 0x766daff;
constexpr uint64_t root_bytes = 8380219392ULL;
constexpr uint64_t reserve_blocks = 0x40000;

inline bool plan(bool dedicated, uint64_t first, uint64_t last, uint64_t image,
                 uint64_t reserve, uint64_t blocks)
{
    return dedicated && first == partition_first && last == partition_last &&
        image == root_bytes && reserve == reserve_blocks && blocks == window_blocks &&
        window_first == last + 1 - reserve - blocks &&
        window_first >= first + (image + 4095) / 4096 + 1024;
}
}
