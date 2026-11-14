#pragma once
#include "GpuBlitSeq.h"
#include "NativeAdrenoABI.h"
#include "GpuNativeControl.h"
#include "GpuNativeRegisters.h"

enum { GPU_NATIVE_SNAPSHOT_WORDS = 256 * 1024, GPU_NATIVE_ROOT_WORDS = 1024, GPU_NATIVE_PROLOGUE_WORDS = 0, GPU_NATIVE_CLEANUP_WORDS = 21,
    GPU_NATIVE_RAW_WORDS = 30, GPU_NATIVE_CONTEXT_WORDS = 31 };

struct FairladyGpuNativeProgram {
    volatile uint32_t *host, *fenceHost;
    uint64_t address, fence;
    uint32_t words, used, stamp, pending, detail, rejectedCount, rejected[5];
    uint32_t root, entries, contextPending;
};

struct FairladyGpuNativeRunReport {
    uint32_t phase, transfer, reply, idle, observed, expected, fault, ao, contextReady;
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
    uint64_t address, unsigned words, unsigned depth, uint64_t *snapshot, unsigned level = 1)
{
    if (!snapshot || !program.host || !program.address || (program.address & 3) || depth >= 8 || !level || level > 2 || !words ||
        program.address > UINT64_MAX - uint64_t(GPU_NATIVE_SNAPSHOT_WORDS) * 4 ||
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
                    if (!gpuNativeSnapshot(port, program, nested, size, depth + 1, &copied, level)) {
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
                    if (!gpuNativeSnapshot(port, program, nested, size, depth + 1, &copied, opcode == 0x3f ? level + 1 : level)) {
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

static inline bool gpuNativeSource(const FairladyGpuNativeProgram &program, unsigned index,
    unsigned limit, unsigned *offset, unsigned *words)
{
    if (!program.host || !offset || !words || index >= NativeAdrenoAbiMaxBuffers || limit < GPU_NATIVE_ROOT_WORDS ||
        limit > GPU_NATIVE_SNAPSHOT_WORDS || program.address > UINT64_MAX - uint64_t(limit) * 4) return false;
    const unsigned entry = index * 4;
    const uint64_t address = uint64_t(program.host[entry + 1]) | uint64_t(program.host[entry + 2]) << 32;
    if (program.host[entry] != gpuType7(0x3f, 3) || (address & 3) || address < program.address ||
        (address - program.address) / 4 < GPU_NATIVE_ROOT_WORDS || (address - program.address) / 4 >= limit) return false;
    *offset = unsigned((address - program.address) / 4);
    *words = program.host[entry + 3];
    return *words && *words <= limit - *offset;
}

static inline bool gpuNativeSealedRoot(const FairladyGpuNativeProgram &program)
{
    if (!program.host || !program.address || (program.address & 3) || program.rejectedCount ||
        !program.entries || program.entries > NativeAdrenoAbiMaxBuffers ||
        program.root < GPU_NATIVE_ROOT_WORDS || program.root > program.used ||
        program.used > GPU_NATIVE_SNAPSHOT_WORDS || program.words != program.used - program.root ||
        program.words < GPU_NATIVE_PROLOGUE_WORDS + GPU_NATIVE_CLEANUP_WORDS + 1) return false;
    unsigned cursor = program.root;
    for (unsigned index = 0; index < program.entries; index++) {
        unsigned offset = 0, words = 0;
        if (!gpuNativeSource(program, index, program.root, &offset, &words) ||
            cursor > program.used - GPU_NATIVE_CLEANUP_WORDS ||
            words > program.used - GPU_NATIVE_CLEANUP_WORDS - cursor) return false;
        for (unsigned word = 0; word < words; word++)
            if (program.host[cursor++] != program.host[offset + word]) return false;
    }
    if (cursor != program.used - GPU_NATIVE_CLEANUP_WORDS) return false;
    for (unsigned index = 0; index < GPU_NATIVE_CLEANUP_WORDS; index++)
        if (program.host[cursor++] != gpuNativeCleanupWord(index)) return false;
    return true;
}

static inline bool gpuNativeSeal(FairladyGpuNativeProgram &program)
{
    if (!program.host || !program.address || (program.address & 3) || program.rejectedCount ||
        program.root || program.entries || !program.words || program.words % 4 ||
        program.words / 4 > NativeAdrenoAbiMaxBuffers ||
        program.used < GPU_NATIVE_ROOT_WORDS || program.used > GPU_NATIVE_SNAPSHOT_WORDS) return false;
    unsigned total = GPU_NATIVE_PROLOGUE_WORDS + GPU_NATIVE_CLEANUP_WORDS;
    for (unsigned index = 0; index < program.words / 4; index++) {
        unsigned offset = 0, words = 0;
        if (!gpuNativeSource(program, index, program.used, &offset, &words) ||
            total > GPU_NATIVE_SNAPSHOT_WORDS - program.used ||
            words > GPU_NATIVE_SNAPSHOT_WORDS - program.used - total) return false;
        total += words;
    }
    program.entries = program.words / 4;
    program.root = program.used;
    unsigned cursor = program.root;
    for (unsigned index = 0; index < program.entries; index++) {
        unsigned offset = 0, words = 0;
        if (!gpuNativeSource(program, index, program.root, &offset, &words)) return false;
        for (unsigned word = 0; word < words; word++) program.host[cursor++] = program.host[offset + word];
    }
    for (unsigned index = 0; index < GPU_NATIVE_CLEANUP_WORDS; index++)
        program.host[cursor++] = gpuNativeCleanupWord(index);
    program.words = total;
    program.used = cursor;
    return gpuNativeSealedRoot(program);
}

static inline bool gpuNativeCommandReady(const FairladyGpuNativeProgram &program)
{
    return program.pending && program.stamp && program.address && program.fence &&
        program.host && program.fenceHost && gpuNativeSealedRoot(program);
}

static inline bool gpuNativeEnvelope(const FairladyGpuNativeProgram &program, uint32_t *output)
{
    if (!output || program.contextPending || !gpuNativeCommandReady(program)) return false;
    const uint64_t root = program.address + uint64_t(program.root) * 4;
    const uint32_t words[GPU_NATIVE_RAW_WORDS] = {
        0, gpuType7(0x17, 1), 0x80000001,
        gpuType7(0x46, 1), 0x32, gpuType7(0x46, 1), 0x33, gpuType7(0x26, 0),
        gpuType7(0x17, 1), 3, gpuType7(0x65, 1), 0x101,
        gpuType7(0x3f, 3), uint32_t(root), uint32_t(root >> 32), program.words,
        gpuType7(0x26, 0), gpuType7(0x43, 3), 1U << 18, 0, 0,
        gpuType7(0x46, 4), 0x08000031, uint32_t(program.fence),
        uint32_t(program.fence >> 32), program.stamp,
        gpuType7(0x17, 1), 0x88000003, gpuType7(0x65, 1), 0x100
    };
    for (unsigned index = 0; index < GPU_NATIVE_RAW_WORDS; index++) output[index] = words[index];
    return true;
}

static inline bool gpuNativeContextEnvelope(const FairladyGpuNativeProgram &program, uint32_t *output)
{
    if (!output || program.contextPending != 1 || !gpuNativeCommandReady(program)) return false;
    const uint32_t words[GPU_NATIVE_CONTEXT_WORDS] = {
        0, gpuType7(0x17, 1), 0x80000001,
        gpuType7(0x14, 4), 0, uint32_t(program.fence), uint32_t(program.fence >> 32), 0,
        gpuType7(0x17, 1), 0x80000003, gpuType7(0x1f, 1), 0xf,
        gpuType7(0x17, 1), 0x80000003, gpuType7(0x46, 1), 0x26,
        gpuType7(0x17, 1), 0x80000001,
        gpuType4(0x449, 1), 1, gpuType4(0x5e8, 1), 1,
        gpuType7(0x46, 1), 0x31, gpuType7(0x3c, 6), 3, 0x19f, 0, 1, 1, 0
    };
    for (unsigned index = 0; index < GPU_NATIVE_CONTEXT_WORDS; index++) output[index] = words[index];
    return true;
}

static inline bool gpuOwnedNativeCommand(const uint32_t *command, unsigned words, unsigned id,
    const FairladyGpuNativeProgram &program)
{
    uint32_t expected[GPU_NATIVE_CONTEXT_WORDS];
    if (!command || id != 131) return false;
    if (program.contextPending) {
        if (words != GPU_NATIVE_CONTEXT_WORDS || !gpuNativeContextEnvelope(program, expected)) return false;
    } else if (words != GPU_NATIVE_RAW_WORDS || !gpuNativeEnvelope(program, expected)) return false;
    for (unsigned index = 0; index < words; index++) if (command[index] != expected[index]) return false;
    return true;
}
