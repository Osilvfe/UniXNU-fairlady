#include <libkern/libkern.h>
#include <stdint.h>

extern "C" {
extern volatile uint32_t native_legacy_rpc_calls, native_legacy_rpc_selector;
extern volatile int native_legacy_rpc_status;
extern const char fairlady_matched_21h461_build[] = "Fairlady matched 21H461; native17 RPC; isolated RAM Data";

void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    if (line == 0) {
        snprintf(buffer, capacity, "ABI17 rpc=%u sel=%u rc=%x", native_legacy_rpc_calls,
                 native_legacy_rpc_selector, (unsigned)native_legacy_rpc_status);
    } else if (line == 1) {
        snprintf(buffer, capacity, "21H461 native wire; no iOS16 translation");
    } else if (capacity) buffer[0] = 0;
}
}
