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

static bool nativeOwned = true;
static unsigned userPoisoned, poisonedCalls;
static int bootInput;
static FairladyGpuExecReport userExecution;
struct ExecutePort {
    FairladyGpuExecReport *activeExec = nullptr;
    FairladyGpuNativeProgram *activeNative = nullptr;
    int boot = 0, *activeBoot = &boot;
    unsigned fault = 0, submits = 0, cleanups = 0;
    uint64_t clock = 0;
    bool gpuHealth() { return fault != 4 || !submits; }
    uint64_t ticks() { return ++clock; }
    uint64_t frequency() { return 1000; }
    void delay() { ++clock; }
    void fence() {}
    bool gpuIdle() { return fault != 1; }
    bool gpuCommand(const uint32_t *command, unsigned words, unsigned id)
    {
        assert(activeNative && gpuOwnedNativeCommand(command, words, id, *activeNative));
        submits++;
        if (fault == 2) return false;
        assert(gpuNativeSealedRoot(*activeNative));
        const unsigned start = activeNative->words - GPU_NATIVE_CLEANUP_WORDS;
        unsigned threads = 0, cleared[2] = {}, drawState[2] = {};
        for (unsigned cursor = start; cursor < activeNative->words;) {
            const uint32_t header = activeNative->host[cursor++];
            const unsigned count = header & 0x3fff, opcode = (header >> 16) & 127;
            assert(gpuNativeControlPacket(opcode, activeNative->host + cursor, count));
            if (opcode == CP_THREAD_CONTROL) threads = activeNative->host[cursor] & 3;
            if (opcode == CP_SET_DRAW_STATE)
                for (unsigned thread = 0; thread < 2; thread++) if (threads & (1U << thread)) drawState[thread]++;
            if (opcode == CP_SET_AMBLE)
                for (unsigned thread = 0; thread < 2; thread++) if (threads & (1U << thread))
                    cleared[thread] |= 1U << (activeNative->host[cursor + 2] >> 20);
            cursor += count;
        }
        assert(threads == 1 && cleared[0] == 7 && cleared[1] == 7 && drawState[0] == 1 && drawState[1] == 1);
        cleanups++;
        if (fault != 3 && fault != 4) activeNative->fenceHost[0] = activeNative->stamp;
        return true;
    }
} bootPort;
static int gmuBootSerialReady(ExecutePort &, int, int &) { return 0; }
static void FairladyGpuNativePoison() { userPoisoned = 1; poisonedCalls++; }
@EXECUTE@

int main()
{
    assert(gpuType7(0x1b, 2) == 0x709b0002);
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
    uint32_t envelope[19];
    assert(!gpuNativeEnvelope(program, envelope));
    assert(gpuNativeSeal(program) && !gpuNativeSeal(program));
    assert(program.words == 25 && gpuNativeEnvelope(program, envelope));
    assert(gpuRawMaxWords == 32 && gpuOwnedNativeCommand(envelope, 19, 131, program));
    for (unsigned index = 4; index < program.words; index++) {
        storage[index] ^= 1;
        assert(!gpuNativeSealedRoot(program));
        storage[index] ^= 1;
    }
    storage[0] ^= 1; assert(!gpuNativeSealedRoot(program)); storage[0] ^= 1;
    storage[1] ^= 1; assert(!gpuNativeSealedRoot(program)); storage[1] ^= 1;
    const uint32_t rootLength = storage[3];
    storage[3] = UINT32_MAX; assert(!gpuNativeSealedRoot(program)); storage[3] = rootLength;
    program.pending = 0;
    bool safe = false;
    assert(!FairladyGpuNativeExecute(program, &safe) && safe && !program.pending && bootPort.submits == 1 && bootPort.cleanups == 1);
    for (unsigned fault : {1U, 2U, 3U, 4U}) {
        bootPort = ExecutePort{}; bootPort.fault = fault;
        userPoisoned = poisonedCalls = 0; program.pending = 0; safe = true;
        assert(FairladyGpuNativeExecute(program, &safe) && !safe && program.pending && poisonedCalls == 1 && userPoisoned);
    }
    userPoisoned = 0; program.pending = 0; storage[program.words - 1] ^= 1;
    bootPort = ExecutePort{}; safe = true;
    assert(FairladyGpuNativeExecute(program, &safe) == kIOReturnBadArgument && !bootPort.submits && !program.pending);
    storage[program.words - 1] ^= 1;

    auto attempt = [&](std::vector<uint32_t> packet, unsigned used = GPU_NATIVE_ROOT_WORDS) {
        port.objects[0x40000000] = packet;
        program.used = used; program.detail = 0; program.rejectedCount = 0;
        for (auto &header : program.rejected) header = 0;
        return gpuNativeSnapshot(port, program, 0x40000000, unsigned(packet.size()), 0, &copied);
    };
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
    puts("PASS: actual Turnip A8xx prologue, typed controls, immutable BR/BV amble relocation, KMD rejection, sealed both-thread cleanup and production execute failure retention");
}
