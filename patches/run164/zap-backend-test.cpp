#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <string>
#include <vector>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#define FAIRLADY_GPU_SECURE_PLATFORM_H
#define FAIRLADY_GPU_ZAP_PLATFORM_H
#define FAIRLADY_GPU_PREFLIGHT_H

struct FairladyGpuFirmware { const char *name; const uint8_t *data; size_t bytes; };
static void secureSmc64(uint64_t values[8]);
static void gpuZapFence();
#include "GpuZap.cpp"

namespace mock {
static std::string scenario;
alignas(4096) static std::array<uint8_t, 12288> metadata, reserved;
static std::array<uint8_t, 12088> firmware;
static IOBufferMemoryDescriptor *descriptor;
static std::vector<std::vector<uint64_t>> calls;
static std::array<uint8_t, 4096> published;
static unsigned allocations, publications, initialized, setup, authenticated, delays, available;
static bool ready = true, resumed, retried;
static uint64_t metadataAddress = UINT64_C(0x130000000);
}

extern "C" {
const FairladyGpuFirmware fairlady_gpu_firmware[] = {{"gen80200_zap.mbn", mock::firmware.data(), mock::firmware.size()}};
const size_t fairlady_gpu_firmware_count = 1;
void fairlady_gpu_checkpoint(unsigned, unsigned, uint32_t, uint64_t) {}
}

bool FairladyGpuSecureReady() { return mock::ready; }
void IOSleep(unsigned value) { assert(value == 30); mock::delays++; }
void IODelay(unsigned) { assert(false); }

IOBufferMemoryDescriptor *IOBufferMemoryDescriptor::inTaskWithOptions(int, IOOptionBits options, size_t bytes, size_t alignment)
{
    assert(!mock::allocations++ && bytes == 4096 && alignment == 4096 && (options & kIOMapInhibitCache));
    if (mock::scenario == "alloc-fail") return nullptr;
    const uint64_t physical = mock::scenario == "unaligned" ? mock::metadataAddress + 1 :
        mock::scenario == "over-limit" ? UINT64_C(1) << 36 : mock::scenario == "overlap" ? 0x9959a000 : mock::metadataAddress;
    return mock::descriptor = new IOBufferMemoryDescriptor{
        mock::metadata.data() + (mock::scenario == "unaligned-host" ? 4097 : 4096), physical, 4096};
}
IOReturn IOBufferMemoryDescriptor::prepare()
{
    if (mock::scenario == "ready-lost") mock::ready = false;
    return mock::scenario == "prepare-fail" ? 1 : 0;
}
uint64_t IOBufferMemoryDescriptor::getPhysicalSegment(unsigned, IOByteCount *bytes, IOOptionBits)
{
    *bytes = mock::scenario == "short-segment" ? 4095 : this->bytes;
    return physical;
}
IODeviceMemory *IODeviceMemory::withRange(uint64_t address, size_t bytes)
{
    assert(address == 0x9959a000 && bytes == 4096);
    return new IODeviceMemory{address, bytes};
}
IOMemoryMap *IODeviceMemory::map(IOOptionBits options)
{
    assert((options & kIOMapInhibitCache) && (options & kIOMapAnywhere));
    if (mock::scenario == "map-fail") return nullptr;
    return new IOMemoryMap{uintptr_t(mock::reserved.data() + 4096)};
}
static void gpuZapFence()
{
    if (!mock::publications) memcpy(mock::published.data(), mock::metadata.data() + 4096, 4096);
    mock::publications++;
}
static void secureSmc64(uint64_t values[8])
{
    using namespace mock;
    calls.emplace_back(values, values + 8);
    const uint64_t function = values[0];
    values[0] = 0;
    assert(function != 0x42000c1c && function != 0x42000c1e && function != 0x42000c16);
    assert(publications && !memcmp(published.data(), metadata.data() + 4096, 4096));
    if (function == 0x42000601 || function == 0x42000207) {
        available++;
        assert(values[1] == 1);
        values[1] = scenario == "pas-unavailable" ? 0 : 1;
        return;
    }
    assert(available == 5 && values[2] == 13);
    if (function == 0x42000201 || function == 1) {
        assert(values[1] == 0x82 && values[3] == metadataAddress);
        assert(!setup && !authenticated);
        if (scenario == "interrupt-forever") { values[0] = 1; values[6] = 0xfeed; return; }
        if (scenario == "interrupt" && !resumed) {
            if (function != 1) { values[0] = 1; values[6] = 0xfeed; return; }
            assert(values[6] == 0xfeed);
            resumed = true;
        }
        if (scenario == "busy" && !retried) { retried = true; values[0] = uint64_t(-12); return; }
        if (scenario == "busy-forever") { values[0] = uint64_t(-12); return; }
        if (scenario == "init-pending") { values[0] = 2; return; }
        if (scenario == "init-error") { values[1] = 5; return; }
        initialized++;
    } else if (function == 0x42000202) {
        assert(initialized == 1 && values[1] == 3 && values[3] == 0x9959a000 && values[4] == 4096);
        if (scenario == "setup-error") { values[1] = 5; return; }
        setup++;
    } else {
        assert(function == 0x42000205 && values[1] == 1 && setup == 1);
        assert(!memcmp(reserved.data() + 4096, firmware.data() + 4096, 1020));
        for (unsigned index = 1020; index < 4096; index++) assert(!reserved[4096 + index]);
        if (scenario == "auth-error") { values[1] = 5; return; }
        authenticated++;
    }
    values[1] = 0;
}

int main(int count, char **arguments)
{
    assert(count == 3);
    mock::scenario = arguments[1];
    FILE *stream = fopen(arguments[2], "rb");
    assert(stream && fread(mock::firmware.data(), 1, mock::firmware.size(), stream) == mock::firmware.size());
    assert(fgetc(stream) == EOF);
    fclose(stream);
    if (mock::scenario == "bad-image") mock::firmware[0] = 0;
    mock::metadata.fill(0xa5);
    mock::reserved.fill(0xa5);
    if (mock::scenario == "secure-unready") mock::ready = false;
    FairladyGpuZapReport report;
    const bool result = FairladyGpuAuthenticateZap(&report);
    const bool success = mock::scenario == "ok" ||
        mock::scenario == "interrupt" || mock::scenario == "busy";
    assert(result == success && bool(report.authenticated) == success && bool(mock::authenticated) == success);
    assert(mock::allocations <= 1);
    if (success) assert(report.phase == 7 && mock::publications && !report.result);
    if (mock::scenario == "interrupt") assert(mock::resumed && report.interrupted == 1);
    if (mock::scenario == "busy") assert(mock::retried && mock::delays == 1);
    if (mock::scenario == "busy-forever") assert(mock::delays == 20 && report.result == 122);
    if (mock::scenario == "interrupt-forever") assert(report.interrupted == 64 && report.result == 122);
    if (!mock::setup) for (unsigned index = 4096; index < 8192; index++) assert(mock::reserved[index] == 0xa5);
    for (unsigned index = 0; index < 4096; index++)
        assert(mock::metadata[index] == 0xa5 && mock::metadata[8192 + index] == 0xa5 &&
            mock::reserved[index] == 0xa5 && mock::reserved[8192 + index] == 0xa5);
    const unsigned calls = mock::calls.size(), allocations = mock::allocations;
    FairladyGpuZapReport repeat;
    assert(!FairladyGpuAuthenticateZap(&repeat) && repeat.result == 129);
    assert(calls == mock::calls.size() && allocations == mock::allocations);
    printf("PASS: production ZAP backend %s authenticated=%u calls=%u result=%d\n", arguments[1], report.authenticated, calls, report.result);
    delete port.reservedMapping;
    delete mock::descriptor;
}
