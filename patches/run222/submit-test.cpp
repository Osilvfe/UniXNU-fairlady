#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <cmath>
#include "GmuBootSeq.h"
#include "GpuBlitSeq.h"
#include "GpuVmSeq.h"
#include "GpuNative.h"
#include "GpuNativeVm.h"
#include "GpuFillSeq.h"
#include "GpuSurfaceFill.h"
#include "GpuIndirectSeq.h"
#include "GpuBatchSeq.h"
#include "GpuRenderSeq.h"
#include "GpuComposeSeq.h"
#include "GpuScanoutSeq.h"
#include "GpuComposePattern.h"
#include "GpuUser.h"
#include "GpuScanout.h"
#include "GpuPresent.h"
static volatile uint32_t *vmTarget(uint64_t address);
#include "AdrenoPM4.h"
#include <IOKit/IOReturn.h>
#include "SurfaceHostMemory.inc"


static bool mockScanoutAllowed = true;
extern "C" int fairlady_gpu_scanout_allowed(void) { return mockScanoutAllowed; }
bool FairladyGpuScanoutArm(volatile uint32_t *, uint32_t) { return mockScanoutAllowed; }
void FairladyGpuScanoutDisarm() {}

static FairladyGmuBootInput bootInput;
static bool secureReady = true;
static bool FairladyGpuSecureReady() { return secureReady; }
static unsigned FairladyGpuSecureBindings() { return 1; }
static bool FairladyGpuMemoryFault(FairladyGpuBootMemory &, FairladyGpuExecReport *) { return false; }
bool FairladyGpuSurfacePatternLedger(uint32_t, const FgpuPattern &, uint32_t);
IOReturn FairladyGpuSubmitNext(FairladyGmuBootReport *, FairladyGpuExecReport *);
IOReturn FairladyGpuBlitNext(FairladyGmuBootReport *, FairladyGpuExecReport *);

struct Port {
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGmuBootReport boot = {};
    FairladyGmuBootReport *activeBoot = &boot;
    FairladyGpuExecReport stable = {};
    FairladyGpuExecReport *activeExec = &stable;
    FairladyGpuBootMemory *activeDrawMemory = nullptr;
    FairladyGpuFill *activeFill = nullptr;
    FairladyGpuIndirect *activeIndirect = nullptr;
    FairladyGpuNativeProgram *activeNative = nullptr;
    FairladyGpuBatch *activeBatch = nullptr;
    FairladyGpuCommandPool commandPool = {};
    FairladyGpuRender *activeRender = nullptr;
    FairladyGpuCompose *activeCompose = nullptr;
    FairladyGpuScanoutProgram scanoutProgram = {};
    FairladyGpuScanoutProgram *activeScanout = nullptr;
    uint32_t page[1024] = {}, hfi[4096] = {}, surface[3072] = {}, completion[1024] = {};
    uint32_t *commandWords = surface + 2048;
    std::map<unsigned, uint32_t> registers;
    uint64_t now = 0, timerFrequency = 1000000, delayedAt = 0;
    uint32_t delayedIndex = 0, delayedValue = 0;
    unsigned submitBusy = 0, accessDenied = 0, doorbells = 0, deviceWrites = 0;
    bool scanoutSubmission = false;
    uint32_t idleReason = 0, idleAo = UINT32_MAX, rawResult = 0;
    unsigned resets = 0, captures = 0, commandWraps = 0, replyWraps = 0, indirectFetches = 0;
    unsigned batchFetches = 0, batchSizes[5] = {};
    unsigned renderFetches = 0, renderBatches = 0, composeFetches = 0, composeBatches = 0;
    unsigned badMode = 0, healthCalls = 0;
    bool gxActive = true, gxLease = true, rawInFlight = false;
    bool apPending = false, apStarted = false, reenter = false;
    Port()
    {
        boot.phase = 12;
        boot.context.count = 3; boot.context.gmemKiB = 18432;
        boot.sequence = 8;
        boot.ack = 11;
        gpuMemory.prepared = gpuMemory.frozen = 1;
        gpuMemory.translation.attached = gpuMemory.translation.tested = gpuMemory.translation.total = 1;
        gpuMemory.lpac.attached = gpuMemory.lpac.bank = gpuMemory.lpac.total = gpuMemory.lpac.tested = 1;
        gpuMemory.lpac.executeTotal = gpuMemory.lpac.executeTested = 1;
        gpuMemory.fence = {UINT64_C(0x1ff8000010000), sizeof(page), page};
        gpuMemory.ring = {UINT64_C(0x1ff8000020000), 8192, surface};
        gpuMemory.memptrs = {UINT64_C(0x1ff8000030000), sizeof(completion), completion};
        page[0] = stable.fence = 0x47505538;
        stable.phase = 30;
        stable.cpReady = stable.zap.authenticated = 1;
        registers[gmuBootFwResult] = 0x100;
    }
    void enqueue(const std::vector<uint32_t> &packet)
    {
        const unsigned base = 1236, header = 18;
        const unsigned start = hfi[header + 11], aligned = (packet.size() + 3) & ~3U;
        assert((hfi[header + 10] + 1024 - start - 1) % 1024 >= aligned);
        for (unsigned index = 0; index < aligned; index++)
            hfi[base + (start + index) % 1024] = index < packet.size() ? packet[index] : 0xfafafafa;
        hfi[header + 11] = (start + aligned) % 1024;
        if (hfi[header + 11] < start) replyWraps++;
    }
    void emulateBlit(unsigned start) {
        const auto &memory = activeDrawMemory ? *activeDrawMemory : gpuMemory;
        volatile uint32_t *pixels = activeDrawMemory ? vmTarget(memory.ring.address) : surface;
        volatile uint32_t *fences = activeDrawMemory ? vmTarget(memory.memptrs.address) : completion;
        unsigned size = (hfi[212 + start] >> 8) & 255U;
        assert(size <= 32);
        uint32_t command[1024];
        unsigned levels[1024] = {};
        for (unsigned index = 0; index < size; index++) command[index] = hfi[212 + (start + index) % 1024];
        if (activeScanout) {
            uint32_t wrapper[15];
            assert(size == 15);
            for (unsigned index = 0; index < size; index++) wrapper[index] = command[index];
            wrapper[0] = 0;
            assert(gpuOwnedScanoutCommand(wrapper, 15, 131, *activeScanout));
            for (unsigned index = 0; index < 15; index++) {
                wrapper[index] ^= 1;
                assert(!gpuOwnedScanoutCommand(wrapper, 15, 131, *activeScanout));
                wrapper[index] ^= 1;
            }
            size = 3;
            for (unsigned index = 0; index < activeScanout->words; index++) {
                if (badMode == 701 && index < FGPU_COMPOSE_BODY_WORDS) continue;
                command[size] = activeScanout->arena.host[index]; levels[size++] = 1;
            }
            if (badMode != 709) for (unsigned index = 7; index < 15; index++) command[size++] = wrapper[index];
            composeBatches++;
        }
        if (activeCompose) {
            uint32_t wrapper[27];
            for (unsigned index = 0; index < size; index++) wrapper[index] = command[index];
            wrapper[0] = 0;
            assert(gpuOwnedComposeCommand(wrapper, size, 131, *activeCompose));
            for (unsigned index = 0; index < size; index++) {
                wrapper[index] ^= 1;
                assert(!gpuOwnedComposeCommand(wrapper, size, 131, *activeCompose));
                wrapper[index] ^= 1;
            }
            const unsigned parentEnd = size; size = 3;
            for (unsigned part = 0; part < activeCompose->scene.count; part++) {
                const unsigned cursor = 3 + part * 4;
                const uint64_t address = uint64_t(wrapper[cursor + 1]) | uint64_t(wrapper[cursor + 2]) << 32;
                assert(address == gpuCommandAddress(commandPool, activeCompose->storages[part]));
                const unsigned offset = unsigned(address - commandPool.arena.address) / 4;
                uint32_t expected[FGPU_COMPOSE_BODY_WORDS];
                assert(fgpuComposeBody(activeCompose->destination, activeCompose->sources[part], memory.ring.address,
                    activeCompose->sourceAddresses[part], activeCompose->scene.layers[part], expected));
                for (unsigned index = 0; index < FGPU_COMPOSE_BODY_WORDS; index++) assert(commandWords[offset + index] == expected[index]);
                if (!(badMode == 601 && !part)) {
                    for (unsigned index = 0; index < FGPU_COMPOSE_BODY_WORDS; index++) {
                        command[size] = commandWords[offset + index]; levels[size++] = 1;
                    }
                    composeFetches++;
                }
                if (badMode == 609) break;
            }
            if (badMode != 609)
                for (unsigned index = 3 + activeCompose->scene.count * 4; index < parentEnd; index++) command[size++] = wrapper[index];
            composeBatches++;
        }
        if (activeRender) {
            uint32_t wrapper[27];
            for (unsigned index = 0; index < size; index++) wrapper[index] = command[index];
            wrapper[0] = 0;
            assert(gpuOwnedRenderCommand(wrapper, size, 131, *activeRender));
            for (unsigned index = 0; index < size; index++) {
                wrapper[index] ^= 1;
                assert(!gpuOwnedRenderCommand(wrapper, size, 131, *activeRender));
                wrapper[index] ^= 1;
            }
            const unsigned parentEnd = size;
            size = 3;
            for (unsigned part = 0; part < activeRender->frame.count; part++) {
                const unsigned cursor = 3 + part * 4;
                const uint64_t address = uint64_t(wrapper[cursor + 1]) | uint64_t(wrapper[cursor + 2]) << 32;
                assert(address == gpuCommandAddress(commandPool, activeRender->storages[part]));
                const unsigned offset = unsigned(address - commandPool.arena.address) / 4;
                uint32_t expected[FGPU_IB_WORDS];
                assert(fgpuBuildRect(activeRender->layout, activeRender->frame.rects[part], memory.ring.address,
                    memory.memptrs.address, activeRender->stamp, expected));
                for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++)
                    assert(commandWords[offset + index] == expected[index + 2]);
                if (!(badMode == 501 && !part)) {
                    for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++) {
                        command[size] = commandWords[offset + index]; levels[size++] = 1;
                    }
                    renderFetches++;
                }
                if (badMode == 509) break;
            }
            if (badMode != 509)
                for (unsigned index = 3 + activeRender->frame.count * 4; index < parentEnd; index++) command[size++] = wrapper[index];
            renderBatches++;
        }
        if (activeBatch) {
            const unsigned parts = activeBatch->pattern.parts;
            assert(size == 11 + parts * 4 && size <= 27);
            uint32_t wrapper[FGPU_BATCH_RAW_MAX];
            for (unsigned index = 0; index < size; index++) wrapper[index] = command[index];
            wrapper[0] = 0;
            assert(gpuOwnedBatchCommand(wrapper, size, 131, gpuMemory, *activeBatch));
            assert(!gpuOwnedBatchCommand(wrapper, size - 1, 131, gpuMemory, *activeBatch));
            assert(!gpuOwnedBatchCommand(wrapper, size, 130, gpuMemory, *activeBatch));
            for (unsigned index = 0; index < size; index++) {
                wrapper[index] ^= 1;
                assert(!gpuOwnedBatchCommand(wrapper, size, 131, gpuMemory, *activeBatch));
                wrapper[index] ^= 1;
            }
            const unsigned parentEnd = size;
            size = 3;
            for (unsigned part = 0; part < parts; part++) {
                const unsigned cursor = 3 + part * 4;
                const uint64_t address = uint64_t(wrapper[cursor + 1]) | uint64_t(wrapper[cursor + 2]) << 32;
                assert(wrapper[cursor] == gpuType7(0x3f, 3) && wrapper[cursor + 3] == 36);
                assert(address == gpuCommandAddress(commandPool, activeBatch->storages[part]));
                assert(address >= gpuMemory.ring.address + 8192 && address < gpuMemory.ring.address + 12288);
                const unsigned stage = unsigned(address - commandPool.arena.address) / 4;
                uint32_t original[64] = {};
                assert(gpuBuildBlitCommand(memory, 1, original, 64) == 46);
                original[21] = activeBatch->pattern.colors[part]; original[43] = activeFill->stamp;
                original[31] = fgpuPatternFirst(parts, part);
                original[32] = original[31] + fgpuPatternCount(parts, part) - 1;
                for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++)
                    assert(commandWords[stage + index] == original[3 + index]);
                if (!(badMode == 420 && !part)) {
                    const unsigned begin = size;
                    for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++) {
                        command[size] = commandWords[stage + index]; levels[size++] = 1;
                    }
                    if (badMode == 426 && !part) command[begin + 18] ^= 1;
                    batchFetches++;
                }
                if (badMode == 423) break;
            }
            if (badMode != 423)
                for (unsigned index = 3 + parts * 4; index < parentEnd; index++) command[size++] = wrapper[index];
            batchSizes[parts]++;
        }
        if (activeIndirect) {
            assert(size == FGPU_IB_ENVELOPE_WORDS && command[3] == gpuType7(0x3f, 3) && command[6] == FGPU_IB_BODY_WORDS);
            assert(command[1] == gpuType7(0x17, 1) && command[2] == 0x88000001);
            assert(command[7] == gpuType7(0x26, 0) && command[8] == gpuType7(0x46, 4));
            assert(command[13] == gpuType7(0x17, 1) && command[14] == 0x88000003);
            const uint64_t address = uint64_t(command[4]) | uint64_t(command[5]) << 32;
            assert(address == gpuMemory.ring.address + 4096);
            uint32_t wrapper[FGPU_IB_ENVELOPE_WORDS];
            for (unsigned index = 0; index < FGPU_IB_ENVELOPE_WORDS; index++) wrapper[index] = command[index];
            wrapper[0] = 0;
            assert(gpuOwnedIndirectCommand(wrapper, FGPU_IB_ENVELOPE_WORDS, 131, gpuMemory, *activeIndirect));
            for (unsigned index = 0; index < FGPU_IB_ENVELOPE_WORDS; index++) {
                wrapper[index] ^= 1;
                assert(!gpuOwnedIndirectCommand(wrapper, FGPU_IB_ENVELOPE_WORDS, 131, gpuMemory, *activeIndirect));
                wrapper[index] ^= 1;
            }
            const uint32_t oldWrapper[] = {0, gpuType7(0x3f, 3), uint32_t(address), uint32_t(address >> 32), FGPU_IB_WORDS};
            assert(!gpuOwnedIndirectCommand(oldWrapper, 5, 131, gpuMemory, *activeIndirect));
            const uint32_t stagedFirst = surface[1024];
            surface[1024] = gpuType7(0x17, 1);
            assert(!gpuOwnedIndirectCommand(wrapper, FGPU_IB_ENVELOPE_WORDS, 131, gpuMemory, *activeIndirect));
            surface[1024] = stagedFirst;
            uint32_t original[64] = {};
            assert(gpuBuildBlitCommand(memory, 1, original, 64) == 46);
            original[21] = activeFill->color; original[43] = activeFill->stamp;
            for (unsigned index = 0; index < FGPU_IB_BODY_WORDS; index++) {
                assert(surface[1024 + index] == original[3 + index]);
                command[3 + index] = surface[1024 + index];
                levels[3 + index] = 1;
            }
            size = 3 + FGPU_IB_BODY_WORDS;
            if (badMode != 212) {
                for (unsigned index = 7; index < FGPU_IB_ENVELOPE_WORDS; index++) command[size++] = wrapper[index];
            }
            indirectFetches++;
        }
        AdrenoPM4Packet packets[512] = {}; size_t count = 0;
        assert(AdrenoPM4Plan(command + 1, size - 1, packets, 512, &count) == AdrenoPM4Success);
        assert(count > 0);
        for (unsigned cursor = 1; cursor < size;) {
            const uint32_t header = command[cursor++];
            const unsigned type = header >> 28;
            const unsigned words = type == 4 ? header & 127U : header & 0x3fffU;
            const unsigned operation = type == 4 ? (header >> 8) & 0x3ffffU : (header >> 16) & 127U;
            assert(cursor + words <= size);
            if ((activeIndirect || activeBatch || activeRender || activeCompose || activeScanout) && levels[cursor - 1])
                assert(type != 7 || (operation != 0x17 && !(operation == 0x46 && words == 4) && operation != 0x3f));
            if (type == 4) {
                for (unsigned index = 0; index < words; index++) registers[operation + index] = command[cursor + index];
            } else if (operation == 0x2c) {
                if (activeCompose || activeScanout) {
                    assert(words == 1 && command[cursor] == 3 && registers[0x8c17] == 0x30);
                    if (badMode == 201) { cursor += words; continue; }
                    assert(registers[0x8c00] == 0x00f03000 && registers[0x8500] == 0x00f03000 && registers[0xa9bf] == 0xf180);
                    assert(registers[0xb2c0] == 0x500030 && registers[0xb2d2] == 0x20000000 && !registers[0xb2d1]);
                    const uint64_t destination = uint64_t(registers[0x8c18]) | uint64_t(registers[0x8c19]) << 32;
                    const uint64_t source = uint64_t(registers[0xb2c2]) | uint64_t(registers[0xb2c3]) << 32;
                    const unsigned pitch = registers[0x8c1a] << 6, sourcePitch = registers[0xb2c4] >> 3;
                    const unsigned left = registers[0x8505] & 0x3fff, top = registers[0x8505] >> 16;
                    const unsigned right = registers[0x8506] & 0x3fff, bottom = registers[0x8506] >> 16;
                    const unsigned sourceLeft = registers[0x8501] >> 8, sourceTop = registers[0x8503] >> 8;
                    assert(right >= left && bottom >= top && registers[0x8502] >> 8 == sourceLeft + right - left);
                    assert(registers[0x8504] >> 8 == sourceTop + bottom - top);
                    const uint32_t blending = registers[0x8c01];
                    assert(!blending || blending == (1U | (1U << 6) | (7U << 14) | (1U << 19) | (7U << 27)));
                    for (unsigned vertical = top; vertical <= bottom; vertical++)
                        for (unsigned horizontal = left; horizontal <= right; horizontal++) {
                            const uint32_t value = *vmTarget(source + uint64_t(sourceTop + vertical - top) * sourcePitch +
                                (sourceLeft + horizontal - left) * 4);
                            auto *pixel = vmTarget(destination + uint64_t(vertical) * pitch + horizontal * 4);
                            uint32_t result = value;
                            if (blending) {
                                result = 0;
                                for (unsigned channel = 0; channel < 4; channel++) {
                                    const double incoming = double((value >> (channel * 8)) & 255) / 255.0;
                                    const double retained = double((*pixel >> (channel * 8)) & 255) / 255.0;
                                    const double combined = incoming + retained * (1.0 - double(value >> 24) / 255.0);
                                    const uint32_t component = unsigned(std::floor(std::min(1.0, combined) * 255.0 + 0.5));
                                    result |= component << (channel * 8);
                                }
                            }
                            *pixel = result;
                        }
                    deviceWrites++;
                    cursor += words; continue;
                }
                assert(words == 1 && command[cursor] == 3 && registers[0x8c17] == 0x4b);
                const uint64_t address = uint64_t(registers[0x8c18]) | (uint64_t(registers[0x8c19]) << 32);
                assert(address == memory.ring.address + (activeRender ? activeRender->layout.offset : 0));
                if (!activeRender) assert(registers[0x8505] <= registers[0x8506] && registers[0x8506] < 1024);
                if (!activeBatch && !activeRender) assert(registers[0x8505] == 0 && registers[0x8506] == 1023);
                assert(registers[0x88e5] == gpuBlitCcu && registers[0x8c00] == 0x07f04b80);
                if (badMode != 201 && !(activeIndirect && badMode == 210)) {
                    if (activeRender) {
                        const unsigned left = registers[0x8505] & 0x3fff, top = registers[0x8505] >> 16;
                        const unsigned right = registers[0x8506] & 0x3fff, bottom = registers[0x8506] >> 16;
                        const unsigned pitch = registers[0x8c1a] << 6;
                        assert(pitch == activeRender->layout.rowBytes && left <= right && top <= bottom);
                        for (unsigned vertical = top; vertical <= bottom; vertical++)
                            for (unsigned horizontal = left; horizontal <= right; horizontal++)
                                *vmTarget(address + uint64_t(vertical) * pitch + horizontal * 4) = registers[0x8c2c];
                    } else for (unsigned pixel = registers[0x8505]; pixel <= registers[0x8506]; pixel++) pixels[pixel] = registers[0x8c2c];
                    deviceWrites++;
                }
                if (badMode == 202) pixels[registers[0x8505] + (registers[0x8506] - registers[0x8505] < 53 ? 0 : 53)] ^= 1;
                if (badMode == 205) pixels[1800] = 0xdeadbeef;
            } else if (operation == 0x46 && words == 4) {
                if (activeIndirect || activeBatch || activeRender || activeCompose || activeScanout) assert(!levels[cursor - 1] && badMode != 212 && badMode != 423);
                assert(command[cursor] == 0x08000031);
                const uint64_t address = uint64_t(command[cursor + 1]) | (uint64_t(command[cursor + 2]) << 32);
                const unsigned slot = activeFill || activeRender || activeCompose || activeScanout ? 0 : activeExec->blitRound;
                assert(address == memory.memptrs.address + slot * 4);
                if (badMode != 203 && !(activeIndirect && badMode == 210)) {
                    fences[slot] = command[cursor + 3] ^ unsigned(badMode == 204);
                    deviceWrites++;
                }
            }
            cursor += words;
        }
        if (activeIndirect && badMode == 211) surface[1024 + FGPU_IB_BODY_WORDS - 1] ^= 1;
        if (activeBatch && badMode == 424) {
            const uint64_t address = gpuCommandAddress(commandPool, activeBatch->storages[activeBatch->pattern.parts - 1]);
            commandWords[(address - commandPool.arena.address) / 4 + FGPU_IB_BODY_WORDS - 1] ^= 1;
        }
        if (activeBatch && badMode == 425) commandWords[FGPU_IB_BODY_WORDS] = 1;
        if (activeRender && badMode == 502) *vmTarget(memory.ring.address + activeRender->layout.offset) ^= 1;
        if (activeRender && badMode == 505) *vmTarget(memory.ring.address + activeRender->layout.bytes - 4) ^= 1;
        if (activeRender && badMode == 506) commandWords[FGPU_IB_BODY_WORDS] = 1;
        if (activeCompose && badMode == 602) *vmTarget(memory.ring.address + activeCompose->destination.offset) ^= 0x8000;
        if (activeCompose && badMode == 605) *vmTarget(memory.ring.address + activeCompose->destination.bytes - 4) ^= 1;
        if (activeScanout && badMode == 706) activeScanout->arena.host[activeScanout->words] ^= 1;
        if (activeCompose && badMode == 606) commandWords[FGPU_COMPOSE_BODY_WORDS] = 1;
        if (reenter) assert(FairladyGpuBlitNext(activeBoot, activeExec) == kIOReturnBusy);
        hfi[16] = hfi[17];
        if (hfi[16] < start) commandWraps++;
        if (badMode != 206) enqueue({0x10383, command[0], 0});
    }
    void write(unsigned word, uint32_t value)
    {
        if (word != gmuBootDoorbell) {
            registers[word] = value;
            if (word == gmuBootReset && value) resets++;
            return;
        }
        assert(value == 1 && rawInFlight && activeExec && (activeExec->submitPending || activeExec->blitPending ||
            (activeFill && activeFill->pending) || (activeRender && activeRender->pending) || (activeCompose && activeCompose->pending) || (activeScanout && activeScanout->pending)));
        doorbells++;
        const unsigned start = hfi[16];
        if (activeCompose || activeRender || activeIndirect || ((hfi[212 + start] >> 8) & 255U) != 5) { emulateBlit(start); return; }
        uint32_t packet[5];
        for (unsigned index = 0; index < 5; index++) packet[index] = hfi[212 + (start + index) % 1024];
        assert((packet[0] & 255U) == 131 && ((packet[0] >> 8) & 255U) == 5);
        assert(packet[1] == gpuType7(0x3d, 3));
        const uint64_t address = uint64_t(packet[2]) | (uint64_t(packet[3]) << 32);
        assert(address == gpuMemory.fence.address + (activeExec->completed + 1) * 4);
        const unsigned slot = unsigned((address - gpuMemory.fence.address) / 4);
        assert(slot && slot <= gpuSubmitCount && !page[slot]);
        if (reenter) {
            const auto before = *activeExec;
            assert(FairladyGpuSubmitNext(activeBoot, activeExec) == kIOReturnBusy);
            assert(activeExec->submitted == before.submitted && activeExec->completed == before.completed);
        }
        if (badMode != 2 && badMode != 8 && badMode != 10) {
            page[slot] = badMode == 3 ? packet[4] ^ 1U : packet[4];
            deviceWrites++;
        }
        if (badMode == 4) page[900] = 0xdeadbeef;
        if (badMode == 8) {
            delayedAt = now + 17000;
            delayedIndex = slot;
            delayedValue = packet[4];
        }
        hfi[16] = hfi[17];
        if (hfi[16] < start) commandWraps++;
        if (badMode == 1) return;
        enqueue({0x10383, badMode == 5 ? packet[0] ^ (1U << 20) : packet[0], 0});
    }
    uint32_t read(unsigned word)
    {
        if (word == 0x23b0c) return badMode == 6 || badMode == 207 || (activeIndirect && badMode == 212) || (activeBatch && badMode == 423) || (activeRender && badMode == 509) || (activeCompose && badMode == 609) || (activeScanout && badMode == 709) ? 1U << 23 : 0;
        return registers[word];
    }
    uint32_t hfiRead(unsigned index) { return hfi[index]; }
    void hfiWrite(unsigned index, uint32_t value) { hfi[index] = value; }
    void fence() {}
    uint64_t ticks() { return now; }
    uint64_t frequency() { return timerFrequency; }
    void delay()
    {
        if (badMode != 10) now += 1000;
        if (delayedAt && now >= delayedAt) {
            page[delayedIndex] = delayedValue;
            delayedAt = 0;
            deviceWrites++;
        }
    }
    bool gpuAccessReady() { return gxLease && !registers[gmuBootReset]; }
    bool secureWindowReady() { return !rawInFlight && gpuAccessReady(); }
    bool gpuHealth(bool inspectGx = true)
    {
        assert(!inspectGx || !rawInFlight);
        healthCalls++;
        if (badMode == 219 && inspectGx) return false;
        return badMode != 7 && !(badMode == 9 && doorbells) && !(badMode == 208 && doorbells > gpuSubmitCount);
    }
    static int sampleRawFault(Port &port, FairladyGmuBootReport &)
    {
        if (!((port.badMode == 11 && port.doorbells) || (port.badMode == 209 && port.doorbells > gpuSubmitCount))) return 0;
        port.activeExec->asyncFault.kind = 1;
        return 120;
    }
    uint32_t gxPower() { return 0; }
    void capture(FairladyGmuBootReport &) { captures++; }
    int allocate(FairladyGmuMemRequest &, FairladyGmuServiceReport &) { return 89; }
    bool scaleGmu(unsigned) { return false; }
#include "SubmitPort.inc"
};

static Port bootPort;
static bool FairladyGpuCommandArena(FairladyGpuBuffer *arena)
{
    if (!gpuCommandArenaSlice(bootPort.gpuMemory, bootPort.gpuMemory.ring.address, 16384, arena)) return false;
    arena->host = bootPort.commandWords;
    return true;
}
#include "VmSubmitBacking.inc"
#include "SubmitApi.inc"
#include "UserApi.inc"
static void resetPort();
#include "UserProbeMock.inc"
#include "SurfaceFailures.inc"
#include "command-tests.inc"
#include "resource-tests.inc"
#include "owned-tests.inc"
#include "compose-tests.inc"
#include "scanout-tests.inc"
#include "serial-tests.inc"
#include "frame-tests.inc"

static void resetPort()
{
    bootPort = Port();
    bootPort.commandWords = bootPort.surface + 2048;
    bootPort.activeBoot = &bootPort.boot;
    bootPort.activeExec = &bootPort.stable;
    bootPort.gpuMemory.fence.host = bootPort.page;
    bootPort.gpuMemory.ring.host = bootPort.surface;
    bootPort.gpuMemory.memptrs.host = bootPort.completion;
    bootInput = {};
    secureReady = true;
}

int main()
{
    resetPort();
    bootPort.reenter = true;
    auto &state = bootPort.stable;
    for (unsigned serial = 1; serial <= gpuSubmitCount; serial++) {
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
        assert(state.submitted == serial && state.completed == serial && !state.submitPending);
        assert(state.submitObserved == gpuSubmitValue(serial));
        assert(bootPort.activeExec == &bootPort.stable && !bootPort.submitBusy);
    }
    assert(state.phase == 32 && state.submitVerified && state.fence == 0x47505538);
    assert(bootPort.deviceWrites == 8 && bootPort.doorbells == 8);
    assert(bootPort.commandWraps == 0 && bootPort.replyWraps == 0 && bootPort.boot.sequence == 16);
    assert(bootPort.boot.ack == 19 && !bootPort.resets);
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess && bootPort.doorbells == 8);
    bootPort.page[250] ^= 1;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 144);
    assert(bootPort.doorbells == 8 && state.completed == 8 && state.quarantined);
    for (unsigned mode = 1; mode <= 11; mode++) {
        resetPort();
        bootPort.badMode = mode;
        const IOReturn result = FairladyGpuSubmitNext(&bootPort.boot, &state);
        if (mode == 8) {
            assert(result == kIOReturnSuccess && state.completed == 1 && bootPort.now == 17000);
            continue;
        }
        const int expected = mode == 1 || mode == 5 || mode == 11 ? 141 :
            mode == 6 || mode == 9 ? 142 : mode == 2 || mode == 10 ? 143 : mode == 7 ? 145 : 144;
        assert(result == kIOReturnError && state.result == expected && state.quarantined && !state.completed);
        assert(!bootPort.submitBusy && bootPort.activeExec == &state);
        if (mode == 1 || mode == 5 || mode == 6 || mode == 9 || mode == 11)
            assert(bootPort.rawInFlight && !bootPort.resets);
        const unsigned doorbells = bootPort.doorbells, captures = bootPort.captures;
        assert(gpuSubmitStep(bootPort, bootPort.gpuMemory, state) == expected);
        assert(state.result == expected && bootPort.doorbells == doorbells && bootPort.captures == captures);
    }
    for (unsigned invalid = 0; invalid < 18; invalid++) {
        resetPort();
        if (invalid == 0) state.cpReady = 0;
        if (invalid == 1) state.zap.authenticated = 0;
        if (invalid == 2) state.fence = 0;
        if (invalid == 3) bootPort.gpuMemory.frozen = 0;
        if (invalid == 4) bootPort.gpuMemory.lpac.attached = 0;
        if (invalid == 5) bootPort.gpuMemory.fence.bytes = 4;
        if (invalid == 6) bootPort.gpuMemory.fence.host = nullptr;
        if (invalid == 7) bootPort.gpuMemory.fence.address += 4;
        if (invalid == 8) state.submitted = 1;
        if (invalid == 9) state.completed = 9;
        if (invalid == 10) state.submitVerified = 1;
        if (invalid == 11) bootPort.page[1] = gpuSubmitValue(1);
        if (invalid == 12) bootPort.page[0] = 0;
        if (invalid == 13) bootPort.page[1023] = 1;
        if (invalid == 14) bootPort.timerFrequency = 0;
        if (invalid == 15) bootPort.timerFrequency = UINT64_MAX;
        if (invalid == 16) state.phase = 29;
        if (invalid == 17) state.submitPending = 1;
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError);
        assert(state.result == (invalid >= 11 && invalid <= 13 ? 146 : 140));
        assert(!bootPort.doorbells && state.completed == (invalid == 9 ? 9U : 0U));
    }
    resetPort();
    bootPort.submitBusy = 1;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnBusy && !state.result);
    bootPort.submitBusy = 0;
    bootInput.hostRing = true;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnNotReady && !bootPort.doorbells);
    bootInput.hostRing = false;
    FairladyGmuBootReport foreign = bootPort.boot;
    assert(FairladyGpuSubmitNext(&foreign, &state) == kIOReturnNotReady);
    secureReady = false;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnNotReady);
    assert(FairladyGpuSubmitNext(nullptr, &state) == kIOReturnBadArgument);
    assert(FairladyGpuSubmitNext(&bootPort.boot, nullptr) == kIOReturnBadArgument);
    resetPort();
    state.phase = 31;
    state.submitPending = 1;
    state.submitExpected = gpuSubmitValue(1);
    const uint64_t address = bootPort.gpuMemory.fence.address + 4;
    const uint32_t allowed[] = {0, gpuType7(0x3d, 3), uint32_t(address), uint32_t(address >> 32), gpuSubmitValue(1)};
    assert(gpuOwnedSubmitCommand(allowed, 5, 131, bootPort.gpuMemory, state));
    for (unsigned index = 0; index < 5; index++) {
        std::vector<uint32_t> mutated(allowed, allowed + 5);
        mutated[index] ^= 1;
        assert(!gpuOwnedSubmitCommand(mutated.data(), 5, 131, bootPort.gpuMemory, state));
    }
    assert(!gpuOwnedSubmitCommand(allowed, 4, 131, bootPort.gpuMemory, state));
    assert(!gpuOwnedSubmitCommand(allowed, 5, 132, bootPort.gpuMemory, state));
    const uint32_t bootFence[] = {0, gpuType7(0x3d, 3), uint32_t(bootPort.gpuMemory.fence.address),
        uint32_t(bootPort.gpuMemory.fence.address >> 32), 0x47505538};
    assert(!bootPort.gpuCommand(bootFence, 5, 131) && !bootPort.doorbells);
    resetPort();
    bootPort.boot.sequence = 4095;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 141);
    assert(!bootPort.doorbells && !bootPort.rawInFlight);
    resetPort();
    bootPort.now = UINT64_MAX - 10000;
    bootPort.badMode = 2;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 143);

    const auto prepareDraw = []() {
        resetPort();
        for (unsigned serial = 0; serial < gpuSubmitCount; serial++)
            assert(FairladyGpuSubmitNext(&bootPort.boot, &bootPort.stable) == kIOReturnSuccess);
    };
    prepareDraw();
    bootPort.reenter = true;
    for (unsigned round = 1; round <= gpuBlitRounds; round++) {
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess);
        assert(state.blitRound == round && state.blitFence == gpuBlitFence(round));
        assert(state.blitObserved == gpuBlitColor(round) && !state.blitPending);
    }
    assert(state.phase == 36 && state.blitVerified && bootPort.doorbells == gpuSubmitCount + 8);
    assert(gpuBlitLedgerValid(bootPort.gpuMemory, 4));
    assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess && bootPort.doorbells == gpuSubmitCount + 8);
    bootPort.surface[100] ^= 1;
    assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 154);
    for (unsigned mode = 201; mode <= 209; mode++) {
        prepareDraw(); bootPort.badMode = mode;
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnError);
        const int expected = mode == 201 || mode == 203 ? 153 : mode == 206 || mode == 209 ? 151 :
            mode == 207 || mode == 208 ? 152 : 154;
        assert(state.result == expected && state.quarantined && !state.blitRound);
        if (mode >= 206) assert(bootPort.rawInFlight && !bootPort.resets);
        const unsigned doorbells = bootPort.doorbells;
        assert(gpuBlitStep(bootPort, bootPort.gpuMemory, state) == expected && bootPort.doorbells == doorbells);
    }
    for (unsigned invalid = 0; invalid < 7; invalid++) {
        prepareDraw();
        if (invalid == 0) bootPort.gpuMemory.ring.bytes = 4096;
        if (invalid == 1) bootPort.gpuMemory.memptrs.host = nullptr;
        if (invalid == 2) bootPort.gpuMemory.ring.address = bootPort.gpuMemory.fence.address;
        if (invalid == 3) state.blitRound = 5;
        if (invalid == 4) bootPort.surface[0] = 1;
        if (invalid == 5) bootPort.completion[0] = gpuBlitFence(1);
        if (invalid == 6) bootPort.surface[2047] = 1;
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnError);
        assert(state.result == (invalid >= 4 ? 156 : 150) && bootPort.doorbells == gpuSubmitCount);
    }
    prepareDraw();
    state.phase = 34; state.blitPending = 1; state.blitExpected = gpuBlitColor(1);
    for (unsigned part = 1; part <= 2; part++) {
        state.blitPart = part;
        uint32_t command[64] = {};
        const unsigned words = gpuBuildBlitChunk(bootPort.gpuMemory, 1, part, command, 64);
        assert(words == (part == 1 ? 30U : 17U) && words <= gpuRawMaxWords);
        assert(gpuOwnedBlitCommand(command, words, 131, bootPort.gpuMemory, state));
        for (unsigned index = 0; index < words; index++) {
            command[index] ^= 1;
            assert(!gpuOwnedBlitCommand(command, words, 131, bootPort.gpuMemory, state));
            command[index] ^= 1;
        }
        assert(!gpuOwnedBlitCommand(command, words + 1, 131, bootPort.gpuMemory, state));
        assert(!gpuOwnedBlitCommand(command, words, 132, bootPort.gpuMemory, state));
    }
    uint32_t oversized[64] = {};
    assert(gpuBuildBlitCommand(bootPort.gpuMemory, 1, oversized, 64) == 46);
    assert(!bootPort.gpuCommand(oversized, 46, 131));
    for (unsigned address : {0x8500U, 0x8505U, 0x88e5U, 0x8c00U, 0x8c01U, 0x8c17U, 0x8c2cU, 0xa9bfU, 0xb2d2U}) {
        uint32_t expected = 0;
        assert(AdrenoPM4Type4(address, 1, &expected) == AdrenoPM4Success && gpuType4(address, 1) == expected);
    }
    resetPort();
    resetVm();
    for (unsigned serial = 0; serial < gpuSubmitCount; serial++)
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    for (unsigned round = 0; round < gpuBlitRounds; round++)
        assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(FairladyGpuVmTest(&bootPort.boot, &state) == kIOReturnSuccess);
    assert(state.vmStage == 10 && state.vmRound == 8 && state.vmVerified && !state.vmPending);
    assert(state.vmPhysical[0] != state.vmPhysical[1] && testVm.live.generation == 4 && testVm.syncs == 8);
    const unsigned sent = bootPort.doorbells;
    assert(FairladyGpuVmTest(&bootPort.boot, &state) == kIOReturnSuccess && bootPort.doorbells == sent);
    assert(!bootPort.activeDrawMemory && bootPort.activeExec == &bootPort.stable && !bootPort.submitBusy);
    for (unsigned mode : {203U, 206U, 300U}) {
        resetPort(); resetVm();
        for (unsigned serial = 0; serial < gpuSubmitCount; serial++)
            assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
        for (unsigned round = 0; round < gpuBlitRounds; round++)
            assert(FairladyGpuBlitNext(&bootPort.boot, &state) == kIOReturnSuccess);
        bootPort.badMode = mode;
        staleTranslation = mode == 300;
        assert(FairladyGpuVmTest(&bootPort.boot, &state) == kIOReturnError);
        assert(state.quarantined && state.vmPending && !state.vmVerified && testVm.allocated == 255);
        const unsigned current = mode == 300 ? 1 : 0;
        assert(testVm.objects[current].references == 1 && testVm.objects[current].mapped);
        assert(testVm.live.generation == (mode == 300 ? 3U : 1U));
        assert(!gpuVmFree(testVm, testVm.objects[current].handle) && !bootPort.resets);
        assert(!bootPort.activeDrawMemory && bootPort.activeExec == &bootPort.stable && !bootPort.submitBusy);
    }
    puts("PASS: dynamic A/B same-IOVA actual wrapper, actual BO/core leaf walks, eight A2D fills, old-PA isolation and complete retirement");
    testUserProbe();
    testSurfaceFailures();
    testCommandResources();
    testBatchFailures();
    testPersistentCommands();
    testScanoutCopy();
    testContinuousScanout();
    testFrameScanout();
    testCompositionApi();
    testCompositionFailures();
    testOwnedResources();
    testLinearResourceReads();
    testResourceLayouts();
    testResourceFailures();
    puts("PASS: actual 8-task serial contract plus actual 2D submit/API/RAW/idle/capture with simulated firmware: four A2D fills, 4096 validated pixels, CACHE_CLEAN device fences, exact 30/17-word packet-boundary PM4 whitelist and oversized-46 refusal, complete target/guard/fence ledgers, reentry, stale/missing/corrupt pixels and fences, missing ACK, idle/health/CM3 failures, no in-flight reset, first-failure retention, post-completion corruption and invalid resources");
}
