#pragma once
#include <stdint.h>
#include <stddef.h>
#include <strings.h>
#include <IOKit/IOReturn.h>
using IOOptionBits = unsigned;
using IOByteCount = uint64_t;
enum { kIODirectionInOut = 1, kIOMemoryPhysicallyContiguous = 2, kIOMemoryMapperNone = 4,
       kIOMapAnywhere = 8, kIOMapInhibitCache = 16 };
constexpr int kernel_task = 0;
void IOSleep(unsigned);
void IODelay(unsigned);
