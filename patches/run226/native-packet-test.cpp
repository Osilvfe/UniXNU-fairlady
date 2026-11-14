#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <vector>
#include "GpuNativeSubmit.h"
#include "GpuNativePacket.h"
#include "adreno_pm4.xml.h"

struct PacketPort {
    std::map<uint64_t, std::vector<uint32_t>> commands;
    unsigned queries = 0;
    bool range(uint64_t address, uint64_t bytes, bool write)
    {
        queries++;
        const uint64_t base = write ? 0x40000000 : address >= 0x50000000 ? 0x50000000 : 0x40000000;
        return bytes && !(address & 3) && address >= base && address - base < 65536 &&
            bytes <= 65536 - (address - base);
    }
    const volatile uint32_t *command(uint64_t address, uint64_t bytes)
    {
        for (auto &entry : commands) if (!(address & 3) && address >= entry.first &&
            address - entry.first < entry.second.size() * 4 && bytes <= entry.second.size() * 4 - (address - entry.first))
            return entry.second.data() + (address - entry.first) / 4;
        return nullptr;
    }
    bool packet(unsigned opcode, const volatile uint32_t *data, unsigned words)
    { return gpuNativePacket(*this, opcode, data, words); }
};
struct tu_cs { uint32_t data[16] = {}; uint32_t *cur = data; };
enum chip { A7XX = 7, A8XX = 8 };
static void tu_cs_emit(tu_cs *stream, uint32_t value) { assert(stream->cur < stream->data + 16); *stream->cur++ = value; }
static void tu_cs_emit_pkt7(tu_cs *stream, adreno_pm4_type3_packets opcode, unsigned words)
{ tu_cs_emit(stream, gpuType7(opcode, words)); }
@WFI@
template <chip CHIP>
@BARRIER@

struct Packet { unsigned opcode; std::vector<uint32_t> words; };
int main()
{
    PacketPort port;
    const uint32_t base = 0x40000000;
    const std::vector<Packet> accepted = {
        {CP_NOP, {0x12345678}}, {CP_WAIT_MEM_WRITES, {}}, {CP_WAIT_FOR_ME, {}}, {CP_WAIT_FOR_IDLE, {}},
        {CP_CCHE_INVALIDATE, {}}, {CP_BARRIER, {1}}, {CP_THREAD_CONTROL, {0x88000003}},
        {CP_BV_BR_COUNT_OPS, {2, 1}}, {CP_BV_BR_COUNT_OPS, {1}}, {CP_BV_BR_COUNT_OPS, {3}},
        {CP_BV_BR_COUNT_OPS, {4}}, {CP_WAIT_TIMESTAMP, {0x12, 0, 0}},
        {CP_RESOURCE_LIST, {0, 0}}, {CP_RESOURCE_LIST, {0, 1, base, 0}},
        {CP_RESOURCE_LIST, {1, base, 0x80000000, 0}},
        {CP_DRAW_PRED_ENABLE_GLOBAL, {1}}, {CP_DRAW_PRED_ENABLE_LOCAL, {1}},
        {CP_SKIP_IB2_ENABLE_GLOBAL, {0}}, {CP_SKIP_IB2_ENABLE_LOCAL, {0}},
        {CP_SET_MODE, {1}}, {CP_SET_VISIBILITY_OVERRIDE, {1}}, {CP_SCOPE_CNTL, {0}},
        {CP_MODIFY_TIMESTAMP, {0x10000001}}, {CP_REG_RMW, {0xa9b0, 0xffffffff, 1}},
        {CP_REG_RMW, {0xa0080000, 0xa9b1, 0xffffffff}},
        {CP_DRAW_AUTO, {0x80, 1, base, 0, 0, 16}},
        {CP_DRAW_INDIRECT, {0x80, base, 0}}, {CP_DRAW_INDX_INDIRECT, {0, base + 64, 0, 16, base, 0}},
        {CP_DRAW_INDIRECT_MULTI, {0x80, 2, 1, base, 0, 16}},
        {CP_DRAW_INDIRECT_MULTI, {0, 4, 1, base + 64, 0, 16, base, 0, 20}},
        {CP_DRAW_INDIRECT_MULTI, {0x80, 6, 1, base, 0, base + 256, 0, 16}},
        {CP_DRAW_INDIRECT_MULTI, {0, 7, 1, base + 64, 0, 16, base, 0, base + 256, 0, 20}},
        {CP_BLIT, {3}}, {CP_SET_BIN_DATA5_OFFSET, {1, 0, 0, 0}},
        {CP_SET_BIN_DATA5_OFFSET, {0x10000001, 15, 0, 0, 0}}, {CP_RUN_OPENCL, {0}},
        {CP_LOAD_STATE6_FRAG, {(1U << 22) | (1U << 14), 0, 0, 1, 2, 3, 4}},
        {CP_LOAD_STATE6_GEOM, {(1U << 22) | (2U << 16), base, 0}},
        {CP_EXEC_CS, {0, 1, 1, 1}}, {CP_EXEC_CS_INDIRECT, {0, base, 0, 0}},
        {CP_SET_SUBDRAW_SIZE, {128}}, {CP_DRAW_INDX_OFFSET, {0x80, 1, 3, 0}},
        {CP_DRAW_INDX_OFFSET, {0x400, 1, 3, 0, base, 0, 16}},
        {CP_REG_TEST, {0x82000000, 1, 1}}, {CP_REG_TEST, {0x830}},
        {CP_WAIT_REG_MEM, {0x13, base, 0, 0, 0xffffffff, 16}},
        {CP_WAIT_REG_MEM, {0x33, 0, 0, 0, 0xffffffff, 0}},
        {CP_MEM_WRITE, {base, 0, 1}}, {CP_REG_TO_MEM, {0x380 | (22U << 18) | (1U << 30), base, 0}},
        {CP_REG_TO_MEM, {0x8e7 | (2U << 18) | (1U << 30), base, 0}},
        {CP_INDIRECT_BUFFER, {base, 0, 4}}, {CP_MEM_TO_REG, {0x830 | (1U << 19), base, 0}},
        {CP_SET_DRAW_STATE, {1U << 18, 0, 0}}, {CP_COND_EXEC, {base, 0, base + 4, 0, 0, 0}},
        {CP_COND_WRITE5, {0x113, base, 0, 0, 0xffffffff, base + 4, 0, 1}},
        {CP_EVENT_WRITE7, {0x31}}, {CP_EVENT_WRITE7, {0x08000031, base, 0, 1}},
        {CP_EVENT_WRITE7, {0x08100031, base, 0, 1, 0}}, {CP_EVENT_WRITE7, {0x08200001, base, 0}},
        {CP_EVENT_WRITE7, {0x09200001, 0}}, {CP_EVENT_WRITE7, {0x08001021, base, 0}},
        {CP_EVENT_WRITE7, {0x08400001, base, 0, 0x830, 1}},
        {CP_EVENT_WRITE7, {0x00080001, base, 0}},
        {CP_COND_REG_EXEC, {0x10000000, 0}}, {CP_COND_REG_EXEC, {0x34000000, 0}},
        {CP_COND_REG_EXEC, {0x52000000, 0}}, {CP_COND_REG_EXEC, {0x20000830, 0x831, 0}},
        {CP_COND_REG_EXEC, {0x40000830, 1, 0}},
        {CP_MEM_TO_SCRATCH_MEM, {1, 0, base, 0}}, {CP_REG_TO_SCRATCH, {0xa9b0}},
        {CP_SCRATCH_TO_REG, {0xa9b0}}, {CP_SCRATCH_WRITE, {0, 0xffffffff}},
        {CP_DRAW_PRED_SET, {0x50, base, 0}}, {CP_SET_AMBLE, {0, 0, 0}},
        {CP_SET_PSEUDO_REG, {8, base, 0, 9, base + 64, 0, 10, base + 128, 0}},
        {CP_CONTEXT_REG_BUNCH, {0x830, 0}}, {CP_WHERE_AM_I, {base, 0}},
        {CP_SET_MARKER, {0x10}}, {CP_REG_WRITE, {4, 0x8801, 0}},
        {CP_MEM_TO_MEM, {0x20000000, base, 0, base + 8, 0}},
        {CP_MEM_TO_MEM, {0x20000002, base, 0, base + 8, 0, base + 16, 0}},
        {CP_MEM_TO_MEM, {0x60000004, base, 0, base, 0, base + 8, 0, base + 16, 0}},
        {CP_MEMCPY, {4, base, 0, base + 16, 0}}
    };
    std::set<unsigned> covered;
    for (const auto &packet : accepted) {
        if (!gpuNativePacket(port, packet.opcode, packet.words.data(), unsigned(packet.words.size()))) {
            fprintf(stderr, "rejected positive opcode=%x words=%zu first=%x\n", packet.opcode,
                packet.words.size(), packet.words.empty() ? 0 : packet.words[0]);
            assert(false);
        }
        covered.insert(packet.opcode);
    }
    for (unsigned opcode : {@EMITTED@}) assert(covered.count(opcode) && gpuNativeOpcode(opcode));
    assert(covered.size() >= 50);
    const std::vector<Packet> rejected = {
        {CP_BARRIER, {}}, {CP_BARRIER, {0}}, {CP_BARRIER, {1, 1}},
        {CP_REG_TO_MEM, {0x37f | (1U << 30), base, 0}},
        {CP_REG_TO_MEM, {0x395 | (2U << 18) | (1U << 30), base, 0}},
        {CP_MEM_TO_REG, {0x8e7, base, 0}}, {CP_MEM_TO_REG, {0x82d | (2U << 19), base, 0}},
        {CP_REG_RMW, {0x8e7, 0xffffffff, 0}}, {CP_REG_RMW, {0x4a9b0, 0xffffffff, 0}},
        {CP_SCRATCH_TO_REG, {0x8e7}}, {CP_REG_TO_SCRATCH, {0x7f000830}}, {CP_SCRATCH_WRITE, {0x700000, 1, 2}},
        {CP_SET_PSEUDO_REG, {0, base, 0}}, {CP_SET_PSEUDO_REG, {1, base, 0}},
        {CP_SET_PSEUDO_REG, {4, base, 0}}, {CP_SET_PSEUDO_REG, {16, base, 0}},
        {CP_SET_PSEUDO_REG, {8, 0x50000000, 0}}, {CP_SET_PSEUDO_REG, {8, 0x60000000, 0}},
        {CP_SET_AMBLE, {base, 0, 3U << 20 | 1}},
        {CP_SCOPE_CNTL, {2}}, {CP_MEM_TO_MEM, {0x20000004, base, 0, base + 8, 0}},
        {CP_MEM_TO_MEM, {0x20000000, 0x50000000, 0, base, 0}},
        {CP_MEM_TO_MEM, {0x20000000, base, 0, 0x60000000, 0}},
        {CP_MEM_TO_MEM, {0x20000008, base, 0, base + 8, 0}},
        {CP_MEMCPY, {UINT32_MAX, base, 0, base, 0}},
        {CP_EVENT_WRITE7, {0x08000031, 0x50000000, 0, 1}},
        {CP_EVENT_WRITE7, {0x08000031, base + 65532, 0, 1, 0}},
        {CP_EVENT_WRITE7, {0x08100031, base + 65532, 0, 1, 0}},
        {CP_EVENT_WRITE7, {0x08001021, base + 65520, 0}},
        {CP_EVENT_WRITE7, {0x09200001, 8}}, {CP_EVENT_WRITE7, {0x08400001, base, 0, 0x8e6, 1}},
        {CP_EVENT_WRITE7, {0x08500001, base, 0}}, {CP_EVENT_WRITE7, {0x88008031, base, 0, 1}},
        {CP_WAIT_REG_MEM, {0x13, 0x60000000, 0, 0, 0, 0}},
        {CP_WAIT_REG_MEM, {0x33, 8, 0, 0, 0, 0}},
        {CP_WAIT_TIMESTAMP, {0x12, 8, 0}},
        {CP_COND_WRITE5, {0x113, base, 0, 0, 0xffffffff, 0x50000000, 0, 1}},
        {CP_RESOURCE_LIST, {0xffffffff, 0}}, {CP_RESOURCE_LIST, {0, 2, base, 0}},
        {CP_RESOURCE_LIST, {1, base, 0x40000000, 0}},
        {CP_DRAW_INDIRECT_MULTI, {0x80, 2, 10000, base, 0, 65536}},
        {CP_DRAW_INDIRECT_MULTI, {0x80, 6, 1, base, 0, 0x60000000, 0, 16}},
        {CP_EXEC_CS_INDIRECT, {0, base + 65532, 0, 0}},
        {CP_MEM_TO_SCRATCH_MEM, {49, 0, base, 0}},
        {CP_MEM_TO_SCRATCH_MEM, {2, 47, base, 0}}
    };
    for (const auto &packet : rejected) if (gpuNativePacket(port, packet.opcode, packet.words.data(), unsigned(packet.words.size()))) {
        fprintf(stderr, "accepted negative opcode=%x words=%zu first=%x\n", packet.opcode,
            packet.words.size(), packet.words.empty() ? 0 : packet.words[0]);
        assert(false);
    }
    for (unsigned opcode : {0x48U, 0x53U, 0x54U, 0x58U, 0x5fU, 0x66U, 0x6bU})
        for (unsigned count = 0; count <= 32; count++) {
            std::vector<uint32_t> data(count, 0);
            assert(!gpuNativePacket(port, opcode, data.data(), count));
        }
    for (unsigned opcode = 0; opcode < 128; opcode++)
        for (unsigned count = 0; count < 32; count++)
            for (uint32_t pattern : {0U, UINT32_MAX, 0x40000000U, 0xaaaaaaaaU}) {
                std::vector<uint32_t> data(count, pattern);
                (void)gpuNativePacket(port, opcode, data.data(), count);
            }

    tu_cs query;
    emit_counter_barrier<A8XX>(&query);
    assert(query.cur - query.data == 3 && query.data[1] == 0x70d90001 && query.data[2] == 1);
    tu_cs_emit_pkt7(&query, CP_REG_TO_MEM, 3);
    tu_cs_emit(&query, CP_REG_TO_MEM_0_REG(0x380) | CP_REG_TO_MEM_0_CNT(22) | CP_REG_TO_MEM_0_64B);
    tu_cs_emit(&query, base); tu_cs_emit(&query, 0);
    port.commands[base] = std::vector<uint32_t>(query.data, query.cur);
    std::vector<uint32_t> storage(GPU_NATIVE_SNAPSHOT_WORDS);
    FairladyGpuNativeProgram program = {};
    program.host = storage.data(); program.address = 0x43e00000; program.used = GPU_NATIVE_ROOT_WORDS;
    uint64_t copied = 0;
    assert(gpuNativeSnapshot(port, program, base, unsigned(query.cur - query.data), 0, &copied));
    const uint32_t barrier = gpuType7(CP_BARRIER, 1), smmu = gpuType7(0x53, 1),
        map = gpuType7(0x58, 1), yield = gpuType7(0x6b, 1);
    port.commands[base] = {barrier, 0, smmu, 0, gpuType7(CP_INDIRECT_BUFFER, 3), base + 4096, 0, 4, yield, 0};
    port.commands[base + 4096] = {map, 0, barrier, 0};
    program.used = GPU_NATIVE_ROOT_WORDS; program.rejectedCount = 0; program.detail = 0;
    assert(!gpuNativeSnapshot(port, program, base, 10, 0, &copied));
    assert(program.rejectedCount == 4 && program.detail == barrier);
    assert(program.rejected[0] == barrier && program.rejected[1] == smmu && program.rejected[2] == map && program.rejected[3] == yield);
    for (unsigned code = 0; code < 100; code++) gpuNativeReject(program, code);
    assert(program.rejectedCount == 5);
    printf("PASS: %zu packet fixtures cover %zu opcodes, pinned A8xx barrier/counters, ownership/RW bounds, protected refusals, shape fuzz and multi-error graph preflight\n",
        accepted.size(), covered.size());
}
