#pragma once
#include <IOKit/IOService.h>
class OSNumber : public OSObject {
    uint64_t value;
public:
    explicit OSNumber(uint64_t input) : value(input) {}
    uint64_t unsigned64BitValue() const { return value; }
};
