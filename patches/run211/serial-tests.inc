struct SerialQueuePeer {
    uint32_t memory[4096] = {}, submitted[16] = {};
    uint64_t now = 0;
    bool consume = true;
    unsigned doorbells = 0;
    uint32_t hfiRead(unsigned index) { return memory[index]; }
    void hfiWrite(unsigned index, uint32_t value) { memory[index] = value; }
    void fence() {}
    uint64_t frequency() { return 1000000; }
    uint64_t ticks() { return now; }
    void delay() { now += 1000; if (consume) memory[16] = memory[17]; }
    uint32_t read(unsigned word) { return word == gmuBootFwResult ? 0x100 : 0; }
    void write(unsigned word, uint32_t)
    {
        if (word != gmuBootDoorbell) return;
        doorbells++;
        const unsigned start = memory[16], words = (memory[212 + start] >> 8) & 255U;
        assert(words <= 16);
        for (unsigned index = 0; index < words; index++) submitted[index] = memory[212 + (start + index) % 1024];
        if (consume) memory[16] = memory[17];
    }
    void capture(FairladyGmuBootReport &) { assert(false); }
    int allocate(FairladyGmuMemRequest &, FairladyGmuServiceReport &) { return 89; }
    bool scaleGmu(unsigned) { return false; }
};

static void testSerialProtocol()
{
    FairladyGmuBootReport state = {};
    state.phase = 12; state.sequence = 4095;
    SerialQueuePeer peer;
    assert(!gmuBootSerialReady(peer, bootInput, state));
    assert(state.sequenceRolling && state.sequence == 4095 && state.sequenceTotal == 4095 && !state.sequenceWraps);
    const uint32_t counter[] = {0x0050036e, 0x1234, 0x5678};
    assert(!gmuBootService(peer, counter, 3, state));
    assert(state.sequence == 0 && state.sequenceWraps == 1 && state.sequenceTotal == 4096 && peer.doorbells == 1);
    assert(peer.submitted[0] == 0x0001066e && peer.submitted[1] == counter[0]);
    for (unsigned index = 0; index < 10000; index++) {
        const uint64_t previous = state.sequenceTotal;
        assert(gmuBootAdvanceSequence(state, gmuBootNextSequence(state)));
        assert(state.sequenceTotal == previous + 1 && state.sequence == (state.sequenceTotal & 4095));
    }
    const auto before = state;
    assert(!gmuBootAdvanceSequence(state, state.sequence));
    assert(!gmuBootAdvanceSequence(state, (state.sequence + 2) & 4095));
    assert(state.sequenceTotal == before.sequenceTotal && state.sequenceWraps == before.sequenceWraps);
    FairladyGmuHfiAck reply = {};
    const uint32_t zeroSent = (15U << 8) | 131U;
    const uint32_t exact[] = {0x10383, zeroSent, 0};
    const uint32_t stale[] = {0x10383, zeroSent | (4095U << 20), 0};
    assert(!gmuHfiDecodeAck(exact, 3, zeroSent, 0x50000, &reply));
    assert(gmuHfiDecodeAck(stale, 3, zeroSent, 0x50000, &reply) == 82);
    state = {}; state.phase = 12; state.sequence = 10;
    peer = {}; peer.memory[17] = 4;
    assert(!gmuBootSerialReady(peer, bootInput, state) && peer.now == 1000);
    state = {}; state.phase = 12; state.sequence = 10;
    peer = {}; peer.memory[17] = 4; peer.consume = false;
    assert(gmuBootSerialReady(peer, bootInput, state) == 80 && peer.now <= 50000 && !state.sequenceRolling && !peer.doorbells);
    state = {}; state.phase = 12; state.sequence = 10;
    peer = {}; peer.memory[28] = 0; peer.memory[29] = 4;
    peer.memory[1236] = 0x10383; peer.memory[1237] = zeroSent;
    assert(gmuBootSerialReady(peer, bootInput, state) == 82 && !state.sequenceRolling && !peer.doorbells);
    state = {}; state.phase = 12; state.sequenceRolling = 1; state.sequence = 1; state.sequenceTotal = 4096;
    peer = {};
    assert(gmuBootSerialReady(peer, bootInput, state) == 79 && !peer.doorbells);
    puts("PASS: production HFI serial drain, original strict boot sequences, service ACK at 4095-to-0, 10000 monotonic messages, exact/stale ACK correlation, queue backpressure and invalid epoch refusal without queue skipping");
}

static void testContinuousScanout()
{
    testSerialProtocol();
    releaseMockQuarantine(); prepareUserProbe();
    userStatus.finished = 1;
    FairladyGpuBuffer arena = {};
    assert(FairladyGpuCommandArena(&arena) && gpuCommandPoolInitialize(bootPort, bootPort.commandPool, arena, gpuVmAddress));
    const FgpuLayout layout = {8, 8, 64, FGPU_BGRA8888, 0, 8192};
    auto *source = makeResourceSurface(layout, 0xff654321);
    auto *destination = makeResourceSurface(layout, 0xa5a55a5a);
    ImportCachePort cache;
    volatile uint32_t *aliases[FGPU_MAX_RESOURCE_PAGES] = {};
    assert(gpuSurfaceCache(cache, source->physical, aliases, 1));
    assert(gpuSurfaceCache(cache, destination->physical, aliases, 1));
    displayStamp = 65530;
    bootPort.boot.sequence = 4093;
    for (unsigned window = 0; window < 2; window++) {
        if (window) {
            bootPort.boot.sequence = 4093;
            bootPort.boot.sequenceTotal = 8189;
        }
        for (unsigned frame = 0; frame < 6; frame++) {
            assert(!FairladyGpuScanoutBegin(1));
            uint32_t input = 0, output = 0;
            assert(!FairladyGpuScanoutBind(layout, source->physical, 1, &input, true));
            assert(!FairladyGpuScanoutBind(layout, destination->physical, 1, &output));
            bool safe = false;
            assert(!FairladyGpuScanoutCopy(output, input, layout, layout, &safe) && safe);
            assert(FairladyGpuScanoutLedger(output, 65531 + window * 6 + frame));
            assert(!FairladyGpuBoMap(output, false) && FairladyGpuBoFree(output));
            assert(!FairladyGpuBoMap(input, false) && FairladyGpuBoFree(input));
            FairladyGpuScanoutEnd(true);
        }
        assert(FairladyGpuScanoutWraps() == window + 1 && bootPort.boot.sequence == 3);
        assert(bootPort.boot.sequenceTotal == (window ? 8195U : 4099U));
    }
    assert(displayStamp == 65542 && !userPoisoned && !bootPort.resets && !testVm.allocated);
    const unsigned sent = bootPort.doorbells;
    displayStamp = UINT32_MAX;
    assert(FairladyGpuScanoutBegin(1) == kIOReturnNotReady && bootPort.doorbells == sent && !bootPort.submitBusy);
    CFRelease(source); CFRelease(destination);
    releaseMockQuarantine();
    puts("PASS: actual scanout API/PM4/fence path at two seeded 12-bit HFI wrap boundaries, nonzero 32-bit device fences across 65535, unchanged boot selftests and safe final-generation exhaustion before DMA");
}

