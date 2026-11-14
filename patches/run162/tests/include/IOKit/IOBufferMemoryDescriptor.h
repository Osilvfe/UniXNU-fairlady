#pragma once
#include <IOKit/IOLib.h>

struct IOBufferMemoryDescriptor {
    uint8_t *host;
    uint64_t physical;
    size_t bytes;
    static IOBufferMemoryDescriptor *inTaskWithOptions(int, IOOptionBits, size_t, size_t);
    IOReturn prepare();
    uint64_t getPhysicalSegment(unsigned, IOByteCount *, IOOptionBits);
    void *getBytesNoCopy() { return host; }
};
