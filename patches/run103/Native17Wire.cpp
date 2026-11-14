#include <libkern/libkern.h>
#include <stdint.h>

extern "C" {
#ifndef XNU_FAIRLADY_SWAP_PATH
#define XNU_FAIRLADY_SWAP_PATH 0
#endif
#if XNU_FAIRLADY_SWAP_PATH
void native_legacy_swap_path_line(char *, size_t);
#endif
extern volatile uint32_t native_legacy_rpc_calls, native_legacy_rpc_selector;
extern volatile int native_legacy_rpc_status;
extern const char fairlady_matched_21h461_build[] = "Fairlady matched 21H461; native17 RPC; isolated RAM Data";

void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    if (line == 0) {
#if XNU_FAIRLADY_SWAP_PATH
        native_legacy_swap_path_line(buffer, capacity);
#else
        snprintf(buffer, capacity, "ABI17 rpc=%u sel=%u rc=%x", native_legacy_rpc_calls,
                 native_legacy_rpc_selector, (unsigned)native_legacy_rpc_status);
#endif
    } else if (line == 1) {
        snprintf(buffer, capacity, "21H461 native wire; no iOS16 translation");
    } else if (capacity) buffer[0] = 0;
}
}
