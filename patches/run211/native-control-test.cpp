#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>
#include <algorithm>
#include "GpuNativeSubmit.h"
#include "GpuNativePacket.h"
#include <IOKit/IOReturn.h>
#include "adreno_pm4.xml.h"

struct CommandPort {
    std::map<uint64_t, std::vector<uint32_t>> objects;
    const volatile uint32_t *command(uint64_t address, uint64_t bytes)
    {
        for (auto &object : objects) if (address >= object.first && address - object.first < object.second.size() * 4 &&
            bytes <= object.second.size() * 4 - (address - object.first) && !(address & 3))
            return object.second.data() + (address - object.first) / 4;
        return nullptr;
    }
    bool range(uint64_t address, uint64_t bytes, bool) { return command(address, bytes) != nullptr; }
    bool packet(unsigned opcode, const volatile uint32_t *data, unsigned words) { return gpuNativePacket(*this, opcode, data, words); }
};

struct tu_cs {
    uint32_t data[256] = {};
    uint32_t *cur = data;
};
struct tu_bo { uint64_t iova; };
struct tu_cs_entry { tu_bo *bo; unsigned offset, size; };
struct tu_vis_stream_patchpoint { uint32_t *data; uint64_t iova; };
struct tu_device;
struct tu_cmd_buffer { tu_device *device = nullptr; unsigned usage_flags = 0; tu_vis_stream_patchpoint vis_stream_count_patchpoint = {}; };
struct Autotune {
    bool emit_preempt_latency_tracking_setup(tu_cmd_buffer *, tu_cs *) { return false; }
};
struct tu_device {
    tu_cs_entry bin_preamble_entry, bin_preamble_bv_entry, switch_back_amble_entry, switch_away_amble_entry;
    Autotune *autotune;
};
enum { A7XX = 7, A8XX = 8, VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT = 4,
    TU_PREDICATE_VTX_STATS_RUNNING = 3, TU_PREDICATE_VTX_STATS_NOT_RUNNING = 4 };
static void tu_cs_set_writeable(tu_cs *, bool) {}
static void tu_cs_emit(tu_cs *stream, uint32_t word) { assert(stream->cur < stream->data + 256); *stream->cur++ = word; }
static void tu_cs_emit_pkt7(tu_cs *stream, adreno_pm4_type3_packets opcode, unsigned words)
{ tu_cs_emit(stream, gpuType7(opcode, words)); }
static void tu_cs_emit_qw(tu_cs *stream, uint64_t address)
{ tu_cs_emit(stream, uint32_t(address)); tu_cs_emit(stream, uint32_t(address >> 32)); }
static uint64_t tu_cs_get_cur_iova(tu_cs *stream) { return 0x40000000 + (stream->cur - stream->data) * 4; }
static void tu7_set_thread_br_patchpoint(tu_cmd_buffer *, tu_cs *stream, bool)
{
    tu_cs_emit_pkt7(stream, CP_THREAD_CONTROL, 1);
    tu_cs_emit(stream, CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR) | CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE);
}
@THREAD@
@PREDICATE@
static void emit_prologue(tu_cmd_buffer *cmd, tu_cs *cs, tu_device *dev)
{
    const unsigned CHIP = A8XX;
@PROLOGUE@
}

namespace ReferenceRing {
enum { AdrenoPM4Success = 0 };
static int AdrenoPM4Type4(unsigned reg, unsigned count, uint32_t *header)
{ *header = gpuType4(reg, count); return 0; }
static int AdrenoPM4Type7(unsigned opcode, unsigned count, uint32_t *header)
{ *header = gpuType7(opcode, count); return 0; }
@REFERENCE_ENUM@
struct Chip { uint32_t perfctr_sram_init_cmd = 0x449, slice_perfctr_sram_init_cmd = 0x5e8, perfctr_sram_init_status = 0x19f; };
struct NativeAdrenoRing {
    uint32_t ring_bytes_ = 4096, storage[1024] = {}, *ring_ = storage, seqno_ = 0;
    uint64_t fence_iova_ = 0;
    Chip chip, *chip_ = &chip;
    uint32_t resetWords() const { return RingResetWords + RingSliceSramWords; }
    int poison() { assert(false); return -1; }
    IOReturn emitPrologue(uint32_t, bool, uint32_t, uint32_t *);
};
@REFERENCE_PACKET@
@REFERENCE_EMIT@
}
static bool nativeOwned = true, nativeContextReady;
static unsigned userPoisoned, poisonedCalls;
static int bootInput;
static FairladyGpuExecReport userExecution;
struct ExecutePort {
    FairladyGpuExecReport *activeExec = nullptr;
    FairladyGpuNativeProgram *activeNative = nullptr;
    int boot = 0, *activeBoot = &boot;
    unsigned fault = 0, submits = 0, contextSubmits = 0, cleanups = 0, maxLevel = 0, threads = 1;
    unsigned contextReset = 0, sramInit = 0, sramWait = 0;
    unsigned cleared[2] = {}, drawState[2] = {}, lastRegisterLevel = 0, registerWrites = 0;
    uint32_t lastRegisterValue = 0, rawResult = 0, idleReason = 0;
    uint64_t clock = 0, rate = 1000;
    bool gpuHealth() { return fault != 4 || !submits; }
    uint64_t ticks() { return ++clock; }
    uint64_t frequency() { return rate; }
    void delay() { ++clock; }
    void fence() {}
    bool gpuIdle() { return activeNative->contextPending ? fault != 6 : fault != 1; }
    bool stream(const volatile uint32_t *data, unsigned words, unsigned level, unsigned entryThreads = 3)
    {
        if (level > 2) return false;
        maxLevel = std::max(maxLevel, level);
        for (unsigned cursor = 0; cursor < words;) {
            const uint32_t header = data[cursor++];
            const unsigned type = header >> 28, count = type == 4 ? header & 127 : header & 0x3fff;
            if (count > words - cursor) return false;
            if (type == 4) {
                if (activeNative->contextPending) {
                    const unsigned reg = (header >> 8) & 0x3ffff;
                    if ((reg != 0x449 && reg != 0x5e8) || count != 1 || data[cursor] != 1 || !contextReset) return false;
                    sramInit |= reg == 0x449 ? 1 : 2;
                } else {
                    registerWrites++; lastRegisterValue = data[cursor + count - 1]; lastRegisterLevel = level;
                }
            } else if (type == 7) {
                const unsigned opcode = (header >> 16) & 127;
                if (opcode == CP_THREAD_CONTROL) {
                    threads = data[cursor] & 3;
                    if (level && (threads & ~entryThreads)) return false;
                }
                if (opcode == CP_RESET_CONTEXT_STATE) {
                    if (level || !activeNative->contextPending || count != 1 || data[cursor] != 0xf || threads != 3) return false;
                    contextReset++;
                }
                if (opcode == CP_WAIT_REG_MEM && activeNative->contextPending) {
                    if (!contextReset || sramInit != 3 || data[cursor] != 3 || data[cursor + 1] != 0x19f ||
                        data[cursor + 2] || data[cursor + 3] != 1 || data[cursor + 4] != 1 || data[cursor + 5]) return false;
                    sramWait++;
                }
                if (opcode == CP_WAIT_TIMESTAMP && activeNative->contextPending) {
                    const uint64_t address = uint64_t(data[cursor + 1]) | uint64_t(data[cursor + 2]) << 32;
                    if (data[cursor] || address != activeNative->fence || data[cursor + 3] || activeNative->fenceHost[0]) return false;
                }
                if (opcode == CP_INDIRECT_BUFFER) {
                    const uint64_t address = uint64_t(data[cursor]) | uint64_t(data[cursor + 1]) << 32;
                    const unsigned size = data[cursor + 2];
                    if (count != 3 || address < activeNative->address || (address & 3) ||
                        (address - activeNative->address) / 4 >= activeNative->used ||
                        size > activeNative->used - (address - activeNative->address) / 4) return false;
                    if (!stream(activeNative->host + (address - activeNative->address) / 4, size, level + 1, threads)) return false;
                }
                if (opcode == CP_SET_DRAW_STATE && (data[cursor] & (1U << 18)))
                    for (unsigned thread = 0; thread < 2; thread++) if (threads & (1U << thread)) drawState[thread]++;
                if (opcode == CP_SET_AMBLE) {
                    const unsigned size = data[cursor + 2] & 0xfffff, type = data[cursor + 2] >> 20;
                    for (unsigned thread = 0; thread < 2; thread++) if (threads & (1U << thread)) {
                        if (size) cleared[thread] &= ~(1U << type);
                        else cleared[thread] |= 1U << type;
                    }
                }
                if (opcode == CP_EVENT_WRITE && count == 4) {
                    const uint64_t address = uint64_t(data[cursor + 1]) | uint64_t(data[cursor + 2]) << 32;
                    if (address != activeNative->fence || data[cursor] != 0x08000031 ||
                        cleared[0] != 7 || cleared[1] != 7 || !drawState[0] || !drawState[1]) return false;
                    if (fault != 3 && fault != 4) activeNative->fenceHost[0] = data[cursor + 3];
                }
            } else return false;
            cursor += count;
        }
        return true;
    }
    bool gpuCommand(const uint32_t *command, unsigned words, unsigned id)
    {
        assert(activeNative && gpuOwnedNativeCommand(command, words, id, *activeNative));
        if (activeNative->contextPending) {
            contextSubmits++;
            if (fault == 5 || !stream(command + 1, words - 1, 0)) return false;
            return contextReset == 1 && sramInit == 3 && sramWait == 1;
        }
        submits++;
        if (fault == 2) return false;
        if (!stream(command + 1, words - 1, 0)) return false;
        assert(threads == 3 && cleared[0] == 7 && cleared[1] == 7 && drawState[0] && drawState[1]);
        cleanups++;
        return true;
    }
} bootPort;static int gmuBootSerialReady(ExecutePort &, int, int &) { return 0; }
static void FairladyGpuNativePoison() { userPoisoned = 1; poisonedCalls++; }
static unsigned failedPhase;
static void gpuNativeExecutionReport(const FairladyGpuNativeProgram &, unsigned phase) { failedPhase = phase; }
@EXECUTE@

enum { NativeQueueCount = 32 };
static uint32_t nativeNextFence, nativeSubmits, nativeRetired, nativeBad, nativeRejectedCount, nativeRejected[5];
static uint32_t nativeCachePhase, nativeCacheHandle;
struct SessionBo {
    volatile uint32_t *host;
    uint64_t bytes, iova;
    uint32_t handle, permissions;
};
struct ActualSession {
    SessionBo objects[2] = {};
    std::vector<uint32_t> storage = std::vector<uint32_t>(GPU_NATIVE_SNAPSHOT_WORDS);
    uint32_t completion = 0;
    FairladyGpuNativeProgram program = {};
    bool queues[32] = {true}, poisoned = false;
    uint64_t completed = 0, fence = 0, fenceBase = 0;
    unsigned cacheCalls = 0, failCacheAt = 0;
    IOReturn arenaStatus = kIOReturnSuccess;
    ActualSession()
    {
        nativeContextReady = false;
        program.host = storage.data(); program.address = 0x43e00000; program.fence = 0x43fff000;
        program.fenceHost = &completion;
    }
    SessionBo *find(uint64_t handle)
    {
        for (auto &object : objects) if (object.handle == handle && handle) return &object;
        return nullptr;
    }
    SessionBo *range(uint64_t address, uint64_t bytes, bool write = false)
    {
        for (auto &object : objects) if (object.handle && address >= object.iova &&
            address - object.iova < object.bytes && bytes <= object.bytes - (address - object.iova) &&
            (!write || (object.permissions & 2))) return &object;
        return nullptr;
    }
    const volatile uint32_t *command(uint64_t address, uint64_t bytes)
    {
        auto *object = range(address, bytes);
        return object ? object->host + (address - object->iova) / 4 : nullptr;
    }
    bool packet(unsigned opcode, const volatile uint32_t *data, unsigned words)
    { return gpuNativePacket(*this, opcode, data, words); }
    bool cache(SessionBo &) { return ++cacheCalls != failCacheAt; }
    IOReturn prepareArena() { return arenaStatus; }
@SUBMIT@
};

static void sessionTests()
{
    uint32_t first[] = {gpuType4(0x8500, 1), 0x1234}, second[] = {gpuType4(0x8c00, 1), 0x5678};
    NativeAdrenoAbiSubmit request = {};
    request.buffer_count = 2;
    request.buffers[0] = {1, 0x40000000, 8};
    request.buffers[1] = {2, 0x40001000, 8};
    for (unsigned mode = 0; mode < 10; mode++) {
        ActualSession session;
        session.objects[0] = {first, 8, 0x40000000, 1, 3};
        session.objects[1] = {second, 8, 0x40001000, 2, 3};
        bootPort = ExecutePort{};
        userPoisoned = poisonedCalls = nativeNextFence = nativeSubmits = nativeRetired = 0;
        nativeBad = nativeRejectedCount = nativeCachePhase = 0;
        NativeAdrenoAbiSubmitReply reply = {};
        second[0] = gpuType4(0x8c00, 1);
        request.wait_fence = 0;
        if (mode == 1) session.failCacheAt = 1;
        if (mode == 2) session.failCacheAt = 3;
        if (mode == 3) bootPort.fault = 2;
        if (mode == 4) second[0] = gpuType7(0x53, 1);
        if (mode == 5) request.wait_fence = 1;
        if (mode == 6) session.arenaStatus = kIOReturnNoMemory;
        if (mode == 7) bootPort.fault = 3;
        if (mode == 8) bootPort.fault = 5;
        if (mode == 9) bootPort.fault = 6;
        const IOReturn result = session.submit(request, &reply);
        if (!mode) {
            assert(!result && reply.fence == 1 && session.completed == 1 && nativeSubmits == 1 && nativeRetired == 1);
            request.wait_fence = reply.fence;
            assert(!session.submit(request, &reply) && reply.fence == 2 && nativeSubmits == 2 && nativeRetired == 2);
            assert(!session.poisoned && bootPort.contextSubmits == 1 && nativeContextReady);
        } else {
            assert(result && !reply.fence && !session.completed && !nativeSubmits && !nativeRetired);
            const bool sent = mode == 2 || mode == 3 || mode == 7;
            const bool attempted = sent || mode == 8 || mode == 9;
            assert(bootPort.submits == unsigned(sent) && nativeNextFence == unsigned(attempted));
            assert(session.poisoned == attempted && bool(userPoisoned) == attempted);
            if (mode == 8 || mode == 9) assert(bootPort.contextSubmits == 1 && session.program.contextPending &&
                !nativeContextReady && failedPhase == (mode == 8 ? 9U : 10U));
            if (mode == 1 || mode == 2)
                assert(nativeCachePhase == (mode == 1 ? 7U : 8U) && nativeCacheHandle == 1);
            if (mode == 4) assert(nativeRejectedCount == 1 && nativeBad == gpuType7(0x53, 1));
            if (mode == 3 || mode == 7) assert(session.program.pending && session.program.host == session.storage.data());
        }
    }
}

int main()
{
    assert(gpuType7(0x1b, 2) == 0x709b0002);
    static_assert(GPU_NATIVE_RAW_WORDS <= gpuRawMaxWords && GPU_NATIVE_CONTEXT_WORDS <= gpuRawMaxWords, "bounded RAW");
    assert(GPU_NATIVE_RAW_WORDS == 30 && GPU_NATIVE_CONTEXT_WORDS == 31);
    uint32_t data[] = {2, 1, 0};
    assert(gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 2));
    data[1] = 65535; assert(gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 2));
    data[1] = 65536; assert(!gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 2));
    for (uint32_t operation : {0U, 3U, 4U, 5U, 0x12U}) {
        data[0] = operation; assert(!gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 2));
    }
    for (uint32_t operation : {1U, 3U, 4U}) {
        data[0] = operation; assert(gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 1));
    }
    data[0] = 2; assert(!gpuNativeControlPacket(CP_BV_BR_COUNT_OPS, data, 1));
    assert(gpuNativeControlPacket(CP_CCHE_INVALIDATE, nullptr, 0));
    assert(!gpuNativeControlPacket(CP_CCHE_INVALIDATE, data, 1));
    for (unsigned tracker : {1U, 2U, 4U}) {
        data[0] = tracker; data[1] = 0x8801;
        assert(gpuNativeControlPacket(CP_REG_WRITE, data, 3));
    }
    for (unsigned tracker : {0U, 3U, 8U, 0x10U}) {
        data[0] = tracker; assert(!gpuNativeControlPacket(CP_REG_WRITE, data, 3));
    }
    data[0] = 4; data[1] = 0x8e7; assert(!gpuNativeControlPacket(CP_REG_WRITE, data, 3));
    data[1] = 0x10000; assert(!gpuNativeControlPacket(CP_REG_WRITE, data, 3));
    for (unsigned threads : {1U, 2U, 3U, 0x88000001U, 0x88000003U}) {
        data[0] = threads; assert(gpuNativeControlPacket(CP_THREAD_CONTROL, data, 1));
    }
    for (unsigned threads : {0U, 4U, 0x40000001U}) {
        data[0] = threads; assert(!gpuNativeControlPacket(CP_THREAD_CONTROL, data, 1));
    }

    CommandPort port;
    port.objects[0x40001000] = {gpuType4(0x8500, 1), 0x777};
    port.objects[0x40002000] = {gpuType4(0x8c00, 1), 0x888};
    tu_bo preamble{0x40001000}, bv{0x40002000};
    Autotune autotune;
    tu_device device{{&preamble, 0, 8}, {&bv, 0, 8}, {}, {}, &autotune};
    tu_cmd_buffer command;
    command.device = &device;
    tu_cs stream;
    emit_prologue(&command, &stream, &device);
    assert(stream.data[0] == 0x709b0002 && stream.data[1] == 2 && stream.data[2] == 1);
    port.objects[0x40000000] = std::vector<uint32_t>(stream.data, stream.cur);
    std::vector<uint32_t> storage(GPU_NATIVE_SNAPSHOT_WORDS, 0xabcdef01);
    uint32_t completion = 0;
    FairladyGpuNativeProgram program = {};
    program.host = storage.data(); program.address = 0x43e00000; program.fence = 0x43fff000;
    program.fenceHost = &completion; program.used = GPU_NATIVE_ROOT_WORDS;
    uint64_t copied = 0;
    assert(gpuNativeSnapshot(port, program, 0x40000000, unsigned(stream.cur - stream.data), 0, &copied));
    unsigned relocated = 0, cursor = GPU_NATIVE_ROOT_WORDS;
    while (cursor < GPU_NATIVE_ROOT_WORDS + stream.cur - stream.data) {
        const unsigned header = storage[cursor++], count = header & 0x3fff;
        if (((header >> 16) & 127) == CP_SET_AMBLE && (storage[cursor + 2] & 0xfffff)) {
            const uint64_t address = uint64_t(storage[cursor]) | uint64_t(storage[cursor + 1]) << 32;
            assert(address >= program.address + (GPU_NATIVE_ROOT_WORDS + stream.cur - stream.data) * 4);
            const unsigned offset = unsigned(address - program.address) / 4;
            assert(storage[offset] == gpuType4(relocated ? 0x8c00 : 0x8500, 1));
            assert(storage[offset + 1] == (relocated ? 0x888U : 0x777U));
            relocated++;
        }
        cursor += count;
    }
    assert(relocated == 2);
    const auto immutable = storage;
    port.objects[0x40001000][1] = 0;
    port.objects[0x40002000][1] = 0;
    port.objects[0x40000000][0] = 0;
    assert(storage == immutable);
    program.host[0] = gpuType7(0x3f, 3);
    program.host[1] = uint32_t(copied); program.host[2] = uint32_t(copied >> 32);
    program.host[3] = unsigned(stream.cur - stream.data); program.words = 4;
    program.stamp = 9; program.pending = 1;
    uint32_t envelope[GPU_NATIVE_RAW_WORDS];
    assert(!gpuNativeEnvelope(program, envelope));
    assert(gpuNativeSeal(program) && !gpuNativeSeal(program));
    assert(program.words == unsigned(stream.cur - stream.data) + GPU_NATIVE_PROLOGUE_WORDS + GPU_NATIVE_CLEANUP_WORDS && gpuNativeEnvelope(program, envelope));
    assert(envelope[13] == program.address + program.root * 4 && envelope[15] == program.words);
    assert(gpuRawMaxWords == 32 && gpuOwnedNativeCommand(envelope, GPU_NATIVE_RAW_WORDS, 131, program));
    for (unsigned index = program.root; index < program.used; index++) {
        storage[index] ^= 1;
        assert(!gpuNativeSealedRoot(program));
        storage[index] ^= 1;
    }
    storage[0] ^= 1; assert(!gpuNativeSealedRoot(program)); storage[0] ^= 1;
    storage[1] ^= 1; assert(!gpuNativeSealedRoot(program)); storage[1] ^= 1;
    const uint32_t rootLength = storage[3];
    storage[3] = UINT32_MAX; assert(!gpuNativeSealedRoot(program)); storage[3] = rootLength;
    assert(envelope[1] == gpuType7(CP_THREAD_CONTROL, 1) && envelope[2] == 0x80000001);
    assert(envelope[3] == gpuType7(CP_EVENT_WRITE, 1) && envelope[4] == CACHE_FLUSH7 &&
        envelope[5] == gpuType7(CP_EVENT_WRITE, 1) && envelope[6] == CACHE_INVALIDATE7);
    assert(envelope[8] == gpuType7(CP_THREAD_CONTROL, 1) && envelope[9] == CP_SET_THREAD_BOTH &&
        envelope[10] == gpuType7(CP_SET_MARKER, 1) && envelope[11] == 0x101);
    ExecutePort late;
    late.activeNative = &program;
    envelope[9] = CP_SET_THREAD_BR;
    assert(!late.stream(envelope + 1, GPU_NATIVE_RAW_WORDS - 1, 0));
    envelope[9] = CP_SET_THREAD_BOTH;
    program.contextPending = 1;
    uint32_t context[GPU_NATIVE_CONTEXT_WORDS];
    assert(!gpuNativeEnvelope(program, envelope) && gpuNativeContextEnvelope(program, context) &&
        gpuOwnedNativeCommand(context, GPU_NATIVE_CONTEXT_WORDS, 131, program));
    ReferenceRing::NativeAdrenoRing reference;
    reference.fence_iova_ = program.fence - 4;
    uint32_t referenceEnd = 0;
    assert(!reference.emitPrologue(0, true, 3, &referenceEnd) && referenceEnd == 39);
    for (unsigned index = 1; index < GPU_NATIVE_CONTEXT_WORDS; index++)
        assert(context[index] == reference.storage[index - 1]);
    assert(!reference.emitPrologue(0, false, 3, &referenceEnd) && referenceEnd == 11);
    program.contextPending = 0;
    assert(gpuNativeEnvelope(program, envelope));
    for (unsigned index = 1; index <= 11; index++) assert(envelope[index] == reference.storage[index - 1]);
    program.contextPending = 1;
    for (unsigned index = 0; index < GPU_NATIVE_CONTEXT_WORDS; index++) {
        context[index] ^= 1;
        assert(!gpuOwnedNativeCommand(context, GPU_NATIVE_CONTEXT_WORDS, 131, program));
        context[index] ^= 1;
    }
    program.contextPending = 0;
    assert(!gpuNativeContextEnvelope(program, context));
    program.pending = 0;
    bool safe = false;
    assert(!FairladyGpuNativeExecute(program, &safe) && safe && !program.pending && bootPort.submits == 1 && bootPort.cleanups == 1 && bootPort.contextSubmits == 1);
    for (unsigned fault : {1U, 2U, 3U, 4U}) {
        bootPort = ExecutePort{}; bootPort.fault = fault; failedPhase = 0;
        userPoisoned = poisonedCalls = 0; program.pending = 0; safe = true;
        assert(FairladyGpuNativeExecute(program, &safe) && !safe && program.pending && poisonedCalls == 1 && userPoisoned);
        assert(failedPhase == (fault == 1 ? 4U : fault == 2 ? 3U : 5U));
    }
    userPoisoned = 0; program.pending = 0; storage[program.root + program.words - 1] ^= 1;
    bootPort = ExecutePort{}; safe = true;
    assert(FairladyGpuNativeExecute(program, &safe) == kIOReturnBadArgument && !bootPort.submits && !program.pending);
    storage[program.root + program.words - 1] ^= 1;

    for (uint64_t rate : {UINT64_C(0), UINT64_C(999), UINT64_C(2000000001)}) {
        bootPort = ExecutePort{}; bootPort.rate = rate;
        userPoisoned = poisonedCalls = 0; program.pending = 0; safe = false; failedPhase = 0;
        assert(FairladyGpuNativeExecute(program, &safe) == kIOReturnNotReady && safe && !program.pending &&
            !bootPort.submits && !poisonedCalls && failedPhase == 1);
    }
    port.objects[0x40001000] = {gpuType4(0x8500, 1), 0x1111};
    port.objects[0x40000000] = {gpuType7(CP_INDIRECT_BUFFER, 3), 0x40001000, 0, 2};
    port.objects[0x40002000] = {gpuType4(0x8c00, 1), 0x2222};
    auto prepare = [&](const std::vector<std::pair<uint64_t, unsigned>> &sources) {
        program = {};
        program.host = storage.data(); program.address = 0x43e00000; program.fence = 0x43fff000;
        program.fenceHost = &completion; program.used = GPU_NATIVE_ROOT_WORDS; program.stamp = 10;
        for (auto source : sources) {
            uint64_t snapshot = 0;
            if (!gpuNativeSnapshot(port, program, source.first, source.second, 0, &snapshot)) return false;
            storage[program.words++] = gpuType7(CP_INDIRECT_BUFFER, 3);
            storage[program.words++] = uint32_t(snapshot); storage[program.words++] = uint32_t(snapshot >> 32);
            storage[program.words++] = source.second;
        }
        return gpuNativeSeal(program);
    };
    assert(prepare({{0x40000000, 4}, {0x40002000, 2}}));
    bootPort = ExecutePort{}; userPoisoned = poisonedCalls = 0; safe = false;
    assert(!FairladyGpuNativeExecute(program, &safe) && safe && bootPort.maxLevel == 2 &&
        bootPort.registerWrites == 2 && bootPort.lastRegisterValue == 0x2222 && bootPort.lastRegisterLevel == 1);
    ExecutePort legacy;
    legacy.activeNative = &program;
    const uint32_t oldWrapper[] = {gpuType7(CP_INDIRECT_BUFFER, 3),
        uint32_t(program.address), uint32_t(program.address >> 32), program.entries * 4};
    assert(!legacy.stream(oldWrapper, 4, 0) && legacy.maxLevel == 2);
    for (auto &source : port.objects) for (auto &word : source.second) word = 0;
    assert(gpuNativeSealedRoot(program));
    const auto original = program;
    program.root = GPU_NATIVE_SNAPSHOT_WORDS; assert(!gpuNativeSealedRoot(program)); program = original;
    program.words++; assert(!gpuNativeSealedRoot(program)); program = original;
    program.entries = NativeAdrenoAbiMaxBuffers + 1; assert(!gpuNativeSealedRoot(program)); program = original;
    std::vector<std::pair<uint64_t, unsigned>> many(NativeAdrenoAbiMaxBuffers, {0x40000000, 1});
    port.objects[0x40000000] = {gpuType7(0x10, 0)};
    assert(prepare(many));
    bootPort = ExecutePort{}; userPoisoned = 0; safe = false;
    assert(!FairladyGpuNativeExecute(program, &safe) && safe && bootPort.maxLevel == 1);
    const unsigned savedRoot = program.root, savedEntries = program.entries, savedUsed = program.used;
    program.root = program.entries = 0; program.words = 4; program.used = GPU_NATIVE_SNAPSHOT_WORDS - 1;
    assert(!gpuNativeSeal(program) && !program.root && !program.entries);
    program.root = savedRoot; program.entries = savedEntries; program.used = savedUsed;
    port.objects[0x40000000] = {gpuType7(CP_INDIRECT_BUFFER, 3), 0x40001000, 0, 4};
    port.objects[0x40001000] = {gpuType7(CP_INDIRECT_BUFFER, 3), 0x40002000, 0, 2};
    port.objects[0x40002000] = {gpuType4(0x8c00, 1), 0x3333};
    assert(!prepare({{0x40000000, 4}}) && !program.pending && program.rejectedCount);
    port.objects[0x40001000] = {gpuType4(0x8500, 1), 0x777};

    auto attempt = [&](std::vector<uint32_t> packet, unsigned used = GPU_NATIVE_ROOT_WORDS) {
        port.objects[0x40000000] = packet;
        program.used = used; program.detail = 0; program.rejectedCount = 0;
        for (auto &header : program.rejected) header = 0;
        return gpuNativeSnapshot(port, program, 0x40000000, unsigned(packet.size()), 0, &copied);
    };
    assert(!attempt({gpuType7(CP_RESET_CONTEXT_STATE, 1), 0xf}));
    const uint32_t amble = gpuType7(CP_SET_AMBLE, 3);
    for (unsigned type = 0; type < 3; type++) {
        assert(attempt({amble, 0, 0, type << 20}));
        assert(attempt({amble, 0x40001000, 0, (type << 20) | 2}));
    }
    for (std::vector<uint32_t> packet : {
        std::vector<uint32_t>{amble, 0, 0, 3U << 20},
        {amble, 0x40001000, 0, (3U << 20) | 2},
        {amble, 0, 0, 1},
        {amble, 0x40001000, 0, 0},
        {amble, 0x40001001, 0, 2},
        {amble, 0x40001000, 0, (1U << 22) | 2},
        {amble, 0x40003000, 0, 2},
        {amble, 0x40001000, 0, 3},
        {amble, 0x40000000, 0, 4},
        {gpuType7(CP_SET_AMBLE, 2), 0, 0},
        {gpuType7(CP_BV_BR_COUNT_OPS, 2), 0x12, 0},
        {gpuType7(CP_REG_WRITE, 3), 4, 0x8e7, 0}
    }) assert(!attempt(packet));
    port.objects[0x40001000] = {gpuType7(0x53, 1), 0};
    assert(!attempt({amble, 0x40001000, 0, 2}) && program.detail == gpuType7(0x53, 1));
    port.objects[0x40001000] = {amble, 0x40000000, 0, 4};
    assert(!attempt({amble, 0x40001000, 0, 4}));
    assert(!attempt({gpuType7(0x10, 0)}, GPU_NATIVE_SNAPSHOT_WORDS + 1));
    assert(!attempt({gpuType7(0x10, 0)}, GPU_NATIVE_ROOT_WORDS - 1));
    assert(!attempt({amble, 0x40001000, 0, 0xfffff}, GPU_NATIVE_SNAPSHOT_WORDS - 4));
    sessionTests();
    puts("PASS: flattened IB1/IB2 framing, private-fence decode, production submit cache/poison phases and actual Turnip A8xx prologue, typed controls, immutable BR/BV amble relocation, KMD rejection, sealed both-thread cleanup and production execute failure retention");
}
