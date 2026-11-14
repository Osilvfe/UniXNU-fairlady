#pragma once
#include "GpuBlitSeq.h"
#include "NativeAdrenoABI.h"
#include "GpuNativeControl.h"
#include "GpuNativeRegisters.h"

enum { GPU_NATIVE_SNAPSHOT_WORDS = 256 * 1024, GPU_NATIVE_ROOT_WORDS = 1024, GPU_NATIVE_CLEANUP_WORDS = 21 };

struct FairladyGpuNativeProgram {
    volatile uint32_t *host, *fenceHost;
    uint64_t address, fence;
    uint32_t words, used, stamp, pending, detail, rejectedCount, rejected[5];
};

static inline bool gpuNativeOpcode(unsigned opcode)
{
    switch (opcode) {
    case 0x10: case 0x12: case 0x13: case 0x14: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
    case 0x1d: case 0x21: case 0x23: case 0x24: case 0x26: case 0x28: case 0x29:
    case 0x2a: case 0x2c: case 0x2e: case 0x2f: case 0x31: case 0x32: case 0x33:
    case 0x34: case 0x35: case 0x36: case 0x38: case 0x39: case 0x3a: case 0x3c:
    case 0x3d: case 0x3e: case 0x3f: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45:
    case 0x46: case 0x47: case 0x49: case 0x4a: case 0x4c: case 0x4d: case 0x4e: case 0x55: case 0x56: case 0x59: case 0x5c:
    case 0x62: case 0x63: case 0x64: case 0x65: case 0x6c: case 0x6d: case 0x73: case 0x75: return true;
    default: return false;
    }
}

static inline void gpuNativeReject(FairladyGpuNativeProgram &program, uint32_t header)
{
    if (!program.rejectedCount) program.detail = header;
    const unsigned stored = program.rejectedCount < 5 ? program.rejectedCount : 5;
    for (unsigned index = 0; index < stored; index++) if (program.rejected[index] == header) return;
    if (program.rejectedCount < 5) program.rejected[program.rejectedCount++] = header;
}

template <class Port>
static bool gpuNativeSnapshot(Port &port, FairladyGpuNativeProgram &program,
    uint64_t address, unsigned words, unsigned depth, uint64_t *snapshot)
{
    if (!snapshot || !program.host || !program.address || (program.address & 3) || depth >= 8 || !words ||
        program.used < GPU_NATIVE_ROOT_WORDS || program.used > GPU_NATIVE_SNAPSHOT_WORDS ||
        words > GPU_NATIVE_SNAPSHOT_WORDS - program.used) return false;
    const auto *source = port.command(address, uint64_t(words) * 4);
    if (!source) return false;
    const unsigned start = program.used;
    program.used += words;
    for (unsigned index = 0; index < words; index++) program.host[start + index] = source[index];
    bool accepted = true;
    for (unsigned cursor = 0; cursor < words;) {
        const uint32_t header = program.host[start + cursor++];
        const unsigned type = header >> 28;
        const unsigned count = type == 4 ? header & 127 : header & 0x3fff;
        if (count > words - cursor) { gpuNativeReject(program, header); return false; }
        if (type == 4) {
            const unsigned reg = (header >> 8) & 0x3ffff;
            if (header != gpuType4(reg, count) || !gpuNativeWritableRegisters(reg, count)) {
                gpuNativeReject(program, header); accepted = false;
            }
        } else if (type == 7) {
            const unsigned opcode = (header >> 16) & 127;
            if (header != gpuType7(opcode, count) || !gpuNativeOpcode(opcode) ||
                !gpuNativeControlPacket(opcode, program.host + start + cursor, count) ||
                !port.packet(opcode, program.host + start + cursor, count)) {
                gpuNativeReject(program, header); accepted = false; cursor += count; continue;
            }
            if (opcode == 0x55) {
                const unsigned offset = start + cursor;
                const unsigned size = program.host[offset + 2] & 0xfffff;
                if (size) {
                    const uint64_t nested = uint64_t(program.host[offset]) | (uint64_t(program.host[offset + 1]) << 32);
                    uint64_t copied = 0;
                    if (!gpuNativeSnapshot(port, program, nested, size, depth + 1, &copied)) {
                        if (!program.rejectedCount) gpuNativeReject(program, header);
                        accepted = false;
                    }
                    program.host[offset] = uint32_t(copied); program.host[offset + 1] = uint32_t(copied >> 32);
                }
            }
            if (opcode == 0x3f || opcode == 0x43) {
                if ((opcode == 0x3f && count != 3) || (opcode == 0x43 && count % 3)) {
                    gpuNativeReject(program, header); accepted = false; cursor += count; continue;
                }
                for (unsigned group = 0; group < count; group += 3) {
                    const unsigned offset = start + cursor + group;
                    const unsigned low = opcode == 0x3f ? offset : offset + 1;
                    const unsigned size = opcode == 0x3f ? program.host[offset + 2] : program.host[offset] & 0xffff;
                    if (!size && opcode == 0x43) continue;
                    const uint64_t nested = uint64_t(program.host[low]) | (uint64_t(program.host[low + 1]) << 32);
                    uint64_t copied = 0;
                    if (!gpuNativeSnapshot(port, program, nested, size, depth + 1, &copied)) {
                        if (!program.rejectedCount) gpuNativeReject(program, header);
                        accepted = false; continue;
                    }
                    program.host[low] = uint32_t(copied); program.host[low + 1] = uint32_t(copied >> 32);
                }
            }
        } else { gpuNativeReject(program, header); accepted = false; }
        cursor += count;
    }
    *snapshot = program.address + uint64_t(start) * 4;
    return accepted;
}

static inline uint32_t gpuNativeCleanupWord(unsigned index)
{
    const uint32_t words[GPU_NATIVE_CLEANUP_WORDS] = {
        gpuType7(0x17, 1), 0x88000003, gpuType7(0x26, 0),
        gpuType7(0x43, 3), 1U << 18, 0, 0,
        gpuType7(0x55, 3), 0, 0, 0,
        gpuType7(0x55, 3), 0, 0, 1U << 20,
        gpuType7(0x55, 3), 0, 0, 2U << 20,
        gpuType7(0x17, 1), 0x88000001
    };
    return index < GPU_NATIVE_CLEANUP_WORDS ? words[index] : 0;
}

static inline bool gpuNativeSealedRoot(const FairladyGpuNativeProgram &program)
{
    if (!program.host || !program.address || (program.address & 3) || program.rejectedCount ||
        program.used < GPU_NATIVE_ROOT_WORDS || program.used > GPU_NATIVE_SNAPSHOT_WORDS ||
        program.words < GPU_NATIVE_CLEANUP_WORDS + 4 || program.words > GPU_NATIVE_ROOT_WORDS ||
        (program.words - GPU_NATIVE_CLEANUP_WORDS) % 4) return false;
    const unsigned end = program.words - GPU_NATIVE_CLEANUP_WORDS;
    for (unsigned index = 0; index < end; index += 4) {
        const uint64_t address = uint64_t(program.host[index + 1]) | uint64_t(program.host[index + 2]) << 32;
        const unsigned words = program.host[index + 3];
        if (program.host[index] != gpuType7(0x3f, 3) || !words || (address & 3) || address < program.address ||
            (address - program.address) / 4 < GPU_NATIVE_ROOT_WORDS ||
            (address - program.address) / 4 >= program.used ||
            words > program.used - (address - program.address) / 4) return false;
    }
    for (unsigned index = 0; index < GPU_NATIVE_CLEANUP_WORDS; index++)
        if (program.host[end + index] != gpuNativeCleanupWord(index)) return false;
    return true;
}

static inline bool gpuNativeSeal(FairladyGpuNativeProgram &program)
{
    if (!program.host || !program.words || program.words % 4 ||
        program.words > GPU_NATIVE_ROOT_WORDS - GPU_NATIVE_CLEANUP_WORDS) return false;
    for (unsigned index = 0; index < GPU_NATIVE_CLEANUP_WORDS; index++)
        program.host[program.words + index] = gpuNativeCleanupWord(index);
    program.words += GPU_NATIVE_CLEANUP_WORDS;
    return gpuNativeSealedRoot(program);
}

static inline bool gpuNativeEnvelope(const FairladyGpuNativeProgram &program, uint32_t *output)
{
    if (!output || !program.pending || !program.stamp || !program.address || !program.fence ||
        !program.host || !program.fenceHost || !gpuNativeSealedRoot(program)) return false;
    const uint32_t words[19] = {0, gpuType7(0x17, 1), 0x88000001,
        gpuType7(0x3f, 3), uint32_t(program.address), uint32_t(program.address >> 32), program.words,
        gpuType7(0x26, 0), gpuType7(0x43, 3), 1U << 18, 0, 0,
        gpuType7(0x46, 4), 0x08000031, uint32_t(program.fence),
        uint32_t(program.fence >> 32), program.stamp, gpuType7(0x17, 1), 0x88000003};
    for (unsigned index = 0; index < 19; index++) output[index] = words[index];
    return true;
}

static inline bool gpuOwnedNativeCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuNativeProgram &program)
{
    uint32_t expected[19];
    if (!command || words != 19 || id != 131 || !gpuNativeEnvelope(program, expected)) return false;
    for (unsigned index = 0; index < 19; index++) if (command[index] != expected[index]) return false;
    return true;
}
