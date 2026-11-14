#pragma once

#include <stddef.h>
#include <stdint.h>

namespace NativeWatchdogABI {

constexpr uint32_t kConnectionType = 1;
constexpr uint32_t kCheckEnabledSelector = 0;

enum class OpenDecision {
    Allowed,
    MissingOutput,
    WrongType,
    NotAdministrator,
};

enum class MethodDecision {
    MonitoringDisabled,
    BadArguments,
    UnsupportedSelector,
};

struct MethodShape {
    uint32_t selector;
    uint32_t scalarInputCount;
    uint32_t scalarOutputCount;
    size_t structureInputSize;
    size_t structureOutputSize;
    bool hasScalarOutput;
    bool hasStructureInputDescriptor;
    bool hasStructureOutputDescriptor;
};

constexpr OpenDecision decideOpen(bool hasOutput, uint32_t type, bool administrator)
{
    return !hasOutput ? OpenDecision::MissingOutput
        : type != kConnectionType ? OpenDecision::WrongType
        : !administrator ? OpenDecision::NotAdministrator
        : OpenDecision::Allowed;
}

constexpr MethodDecision decideMethod(const MethodShape &shape)
{
    if (shape.selector != kCheckEnabledSelector) return MethodDecision::UnsupportedSelector;
    return shape.scalarInputCount != 0 || shape.scalarOutputCount != 1 || !shape.hasScalarOutput ||
        shape.structureInputSize != 0 || shape.structureOutputSize != 0 ||
        shape.hasStructureInputDescriptor || shape.hasStructureOutputDescriptor
        ? MethodDecision::BadArguments : MethodDecision::MonitoringDisabled;
}

}
