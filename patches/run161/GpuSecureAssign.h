#pragma once
#include <stddef.h>
#include <stdint.h>

namespace fairlady_gpu_secure {

enum class Purpose : uint32_t { ContextRecord, PageTable };
enum class Owner : uint32_t { Hlos, Pixel, SharedTable, Unknown };
enum class Result : uint32_t { Success, Invalid, NotReady, Unavailable, PublishFailed, Uncertain };

enum : unsigned {
    metadataBytes = 256,
    regionOffset = 64,
    destinationOffset = 128,
    argumentsOffset = 192,
    assignmentMaxCalls = 64,
    assignmentMaxBusyRetries = 20,
    assignmentBusyDelayMilliseconds = 30,
};

constexpr uint64_t assignFunction = UINT64_C(0x42000c16);
constexpr uint64_t availableFunction = UINT64_C(0x42000601);
constexpr uint64_t physicalLimit = UINT64_C(1) << 36;

struct Region {
    uint64_t physical, bytes;
    Purpose purpose;
    Owner owner;
};

struct alignas(64) Packet {
    uint8_t bytes[metadataBytes];
};

struct Workspace {
    Packet packet;
    uint64_t physical;
    bool retained;
};

struct CallReport {
    uint64_t status, reply, resume;
    unsigned calls, interrupted, busyRetries;
    bool completed;
};

struct TransferReport {
    CallReport query, assignment;
    Result result;
    bool ownershipAttempted, targetQuarantined, metadataRetained;
};

static inline bool physicalRange(uint64_t address, uint64_t bytes, uint64_t alignment)
{
    return address && bytes && !(address & (alignment - 1)) &&
        address < physicalLimit && bytes <= physicalLimit - address;
}

static inline bool overlaps(uint64_t first, uint64_t firstBytes, uint64_t second, uint64_t secondBytes)
{
    return first < second + secondBytes && second < first + firstBytes;
}

static inline bool validRegion(const Region &region, bool reclaim)
{
    if (!physicalRange(region.physical, region.bytes, 4096) ||
        (region.bytes & 4095U) || region.bytes > 2 * 1024 * 1024) return false;
    if (region.purpose != Purpose::ContextRecord && region.purpose != Purpose::PageTable) return false;
    const Owner protectedOwner = region.purpose == Purpose::PageTable ? Owner::SharedTable : Owner::Pixel;
    return region.owner == (reclaim ? protectedOwner : Owner::Hlos);
}

static inline void put32(Packet &packet, unsigned offset, uint32_t value)
{
    for (unsigned index = 0; index < 4; index++) packet.bytes[offset + index] = uint8_t(value >> (8 * index));
}

static inline void put64(Packet &packet, unsigned offset, uint64_t value)
{
    for (unsigned index = 0; index < 8; index++) packet.bytes[offset + index] = uint8_t(value >> (8 * index));
}

static inline bool encode(const Region &region, bool reclaim, uint64_t metadataPhysical,
    Packet &packet, uint64_t registers[8])
{
    for (unsigned index = 0; index < metadataBytes; index++) packet.bytes[index] = 0;
    if (!registers) return false;
    for (unsigned index = 0; index < 8; index++) registers[index] = 0;
    if (!validRegion(region, reclaim) || !physicalRange(metadataPhysical, metadataBytes, 64) ||
        overlaps(region.physical, region.bytes, metadataPhysical, metadataBytes)) return false;
    const bool table = region.purpose == Purpose::PageTable;
    const unsigned sourceBytes = reclaim && table ? 8 : 4;
    const unsigned destinationBytes = !reclaim && table ? 48 : 24;
    put32(packet, 0, !reclaim || table ? 3 : 10);
    if (reclaim && table) put32(packet, 4, 10);
    put64(packet, regionOffset, region.physical);
    put64(packet, regionOffset + 8, region.bytes);
    put32(packet, destinationOffset, reclaim || table ? 3 : 10);
    put32(packet, destinationOffset + 4, reclaim ? 7 : 6);
    if (!reclaim && table) {
        put32(packet, destinationOffset + 24, 10);
        put32(packet, destinationOffset + 28, 4);
    }
    put64(packet, argumentsOffset, sourceBytes);
    put64(packet, argumentsOffset + 8, metadataPhysical + destinationOffset);
    put64(packet, argumentsOffset + 16, destinationBytes);
    registers[0] = assignFunction;
    registers[1] = 0x1117;
    registers[2] = metadataPhysical + regionOffset;
    registers[3] = 16;
    registers[4] = metadataPhysical;
    registers[5] = metadataPhysical + argumentsOffset;
    return true;
}

template <class Port>
static CallReport invoke(Port &port, const uint64_t original[8])
{
    CallReport state = {};
    uint64_t function = original[0], resume = 0;
    for (unsigned attempt = 0; attempt < assignmentMaxCalls; attempt++) {
        uint64_t registers[8];
        for (unsigned index = 0; index < 8; index++) registers[index] = original[index];
        registers[0] = function;
        registers[6] = resume;
        port.smc(registers);
        state.calls++;
        state.status = registers[0];
        state.reply = registers[1];
        state.resume = registers[6];
        if (state.status == 1) {
            state.interrupted++;
            function = 1;
            resume = state.resume;
            continue;
        }
        if (int32_t(uint32_t(state.status)) == -12) {
            if (state.busyRetries == assignmentMaxBusyRetries) return state;
            state.busyRetries++;
            function = original[0];
            resume = 0;
            port.delayMilliseconds(assignmentBusyDelayMilliseconds);
            continue;
        }
        if (state.status == 2 || state.status == 3) return state;
        state.completed = true;
        return state;
    }
    return state;
}

template <class Port>
static Result transfer(Port &port, Region &region, bool reclaim, Workspace &workspace, TransferReport &report)
{
    report = {};
    report.result = Result::Invalid;
    report.targetQuarantined = region.owner == Owner::Unknown;
    report.metadataRetained = workspace.retained;
    if (workspace.retained) return report.result = Result::NotReady;
    if (!validRegion(region, reclaim)) return report.result;
    if (!port.ownsIsolatedRegion(region) || !port.dmaQuiescent(region))
        return report.result = Result::NotReady;
    uint64_t registers[8];
    if (!encode(region, reclaim, workspace.physical, workspace.packet, registers)) return report.result;
    const uint64_t query[8] = {availableFunction, 1, UINT64_C(0x02000c16), 0, 0, 0, 0, 0};
    report.query = invoke(port, query);
    if (!report.query.completed || report.query.status || report.query.reply != 1)
        return report.result = Result::Unavailable;
    if (!port.publishMetadata(workspace.packet, workspace.physical)) return report.result = Result::PublishFailed;
    region.owner = Owner::Unknown;
    workspace.retained = true;
    report.ownershipAttempted = report.targetQuarantined = report.metadataRetained = true;
    report.assignment = invoke(port, registers);
    report.metadataRetained = workspace.retained = !report.assignment.completed;
    if (!report.assignment.completed || report.assignment.status || report.assignment.reply)
        return report.result = Result::Uncertain;
    region.owner = reclaim ? Owner::Hlos :
        region.purpose == Purpose::PageTable ? Owner::SharedTable : Owner::Pixel;
    report.targetQuarantined = false;
    return report.result = Result::Success;
}

}
