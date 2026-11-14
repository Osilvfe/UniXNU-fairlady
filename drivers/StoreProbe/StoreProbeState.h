#pragma once
#include <stdint.h>

struct FairladyStoreProbeState {
    uint32_t state;
    uint32_t mode;
    uint32_t gpt_before;
    uint32_t gpt_after;
    uint32_t header_kind;
    uint32_t tail_zero;
    uint32_t header_crc;
    uint32_t reserved;
    uint64_t first;
    uint64_t blocks;
    uint64_t checked_blocks;
    uint64_t nonzero_blocks;
    uint64_t first_nonzero;
    uint32_t scan_complete;
    uint32_t scan_reserved;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct FairladyStoreProbeState fairlady_store_probe;
#ifdef __cplusplus
}
#endif
