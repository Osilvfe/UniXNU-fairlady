#pragma once
#include <IOKit/IOLib.h>

struct IOMemoryMap {
    uintptr_t base;
    uintptr_t getVirtualAddress() { return base; }
};

struct IODeviceMemory {
    uint64_t physical;
    size_t bytes;
    static IODeviceMemory *withRange(uint64_t, size_t);
    IOMemoryMap *map(IOOptionBits);
    void release() { delete this; }
};
