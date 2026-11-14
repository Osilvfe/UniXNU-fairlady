#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "NativeAdrenoABI.h"
#include "TurnipBootTrace.h"
using VkResult = int;
using kern_return_t = uint32_t;
using mach_vm_address_t = uint64_t;
using mach_vm_size_t = uint64_t;
static constexpr unsigned KERN_SUCCESS = 0, kIOMapAnywhere = 1, kIOMapWriteCombineCache = 0x30, kIOMapCopybackCache = 0x40;
static constexpr int VK_SUCCESS = 0, VK_ERROR_MEMORY_MAP_FAILED = -5;
struct tu_device {};
struct tu_bo { uint64_t darwin_handle = 9, size = 8192; void *map = nullptr; uint32_t darwin_token = 0; bool never_unmap = false; };
static struct { uint32_t conn = 3; NativeAdrenoAbiParams params = {}; } dw;
static FairladyTurnipBootTrace fairladyBootTrace;
static unsigned leaseError, mapError, unmapError, mappedCalls, rollbackCalls, undoCalls;
static uint64_t actualAddress = 0x100000, actualBytes = 8192;
static bool fixed;
static uint32_t mach_task_self() { return 2; }
static kern_return_t dw_call_impl(uint32_t method, const void *input, size_t inputBytes, void *output, size_t outputBytes)
{
    if (method == NativeAdrenoMethodBoCpuMap) {
        assert(inputBytes == sizeof(NativeAdrenoAbiBoCpuMap) && outputBytes == sizeof(NativeAdrenoAbiBoCpuMapReply));
        assert(static_cast<const NativeAdrenoAbiBoCpuMap *>(input)->handle == 9);
        if (leaseError) return leaseError;
        *static_cast<NativeAdrenoAbiBoCpuMapReply *>(output) = {7, 0, 8192};
    } else {
        assert(method == NativeAdrenoMethodBoCpuUnmap && !output && !outputBytes);
        const auto *request = static_cast<const NativeAdrenoAbiBoCpuUnmap *>(input);
        assert(inputBytes == sizeof(*request) && request->handle == 9 && request->token == 7 && !request->reserved);
        ++undoCalls;
    }
    return 0;
}
@CALL@
static kern_return_t IOConnectMapMemory64(uint32_t conn, uint32_t token, uint32_t task,
    mach_vm_address_t *address, mach_vm_size_t *bytes, uint32_t options)
{
    assert(conn == 3 && token == 7 && task == 2 && !*bytes);
    assert(options == (kIOMapWriteCombineCache | (fixed ? 0 : kIOMapAnywhere)));
    assert(*address == (fixed ? 0x200000 : 0));
    ++mappedCalls;
    *address = mapError ? 0 : actualAddress;
    *bytes = mapError ? 0 : actualBytes;
    return mapError;
}
static kern_return_t IOConnectUnmapMemory64(uint32_t conn, uint32_t token, uint32_t task, mach_vm_address_t address)
{ assert(conn == 3 && token == 7 && task == 2 && address == actualAddress); ++rollbackCalls; return unmapError; }
static VkResult vk_errorf(tu_device *, int result, const char *format, ...)
{
    char message[128];
    va_list arguments; va_start(arguments, format); vsnprintf(message, sizeof(message), format, arguments); va_end(arguments);
    return result;
}
#define TU_RMV(...) do {} while (0)
@MAP@
static void reset()
{
    fairladyBootTrace = {};
    leaseError = mapError = unmapError = mappedCalls = rollbackCalls = undoCalls = 0;
    actualAddress = 0x100000; actualBytes = 8192; fixed = false;
}
int main()
{
    tu_device device;
    char message[96];
    auto text = [&] { assert(fairladyTurnipError(fairladyBootTrace, message, sizeof(message))); return message; };
    reset(); tu_bo lease;
    leaseError = 0xe00002c2;
    assert(darwin_bo_map(&device, &lease, nullptr) == -5 && !mappedCalls && !undoCalls);
    assert(strstr(text(), "cpu=1 kr=e00002c2 rpc=13/e00002c2"));
    fairladyTurnipCall(fairladyBootTrace, 4, 0);
    fairladyTurnipCpu(fairladyBootTrace, 2, 0x10000013, false, 0, 8192);
    assert(strstr(text(), "cpu=1 kr=e00002c2 rpc=13/e00002c2"));
    reset(); tu_bo rpc;
    mapError = 0x10000013;
    assert(darwin_bo_map(&device, &rpc, nullptr) == -5 && mappedCalls == 1 && undoCalls == 1 && !rollbackCalls);
    assert(strstr(text(), "cpu=2 kr=10000013") && strstr(message, "n=0/8192 a=0"));
    reset(); tu_bo shortMap;
    actualBytes = 4096;
    assert(darwin_bo_map(&device, &shortMap, nullptr) == -5 && rollbackCalls == 1 && undoCalls == 1 && !shortMap.map);
    assert(strstr(text(), "cpu=2 kr=0") && strstr(message, "n=4096/8192 a=1"));
    reset(); tu_bo held;
    actualBytes = 4096; unmapError = 0xe00002d5;
    assert(darwin_bo_map(&device, &held, nullptr) == -5 && rollbackCalls == 1 && !undoCalls);
    reset(); tu_bo absent;
    actualAddress = 0;
    assert(darwin_bo_map(&device, &absent, nullptr) == -5 && undoCalls == 1 && !rollbackCalls);
    assert(strstr(text(), "n=8192/8192 a=0"));
    reset(); tu_bo valid;
    assert(!darwin_bo_map(&device, &valid, nullptr));
    assert(valid.map == reinterpret_cast<void *>(0x100000) && valid.darwin_token == 7 && valid.never_unmap && !undoCalls);
    assert(strstr(text(), "cpu=2 kr=0 rpc=13/0 c=1 n=8192/8192 a=1"));
    reset(); tu_bo placed;
    fixed = true; actualAddress = 0x200000;
    assert(!darwin_bo_map(&device, &placed, reinterpret_cast<void *>(0x200000)) && placed.map == reinterpret_cast<void *>(0x200000));
    for (unsigned capacity = 2; capacity <= sizeof(message); ++capacity) {
        memset(message, 0x5a, sizeof(message));
        assert(fairladyTurnipError(fairladyBootTrace, message, capacity) < capacity && memchr(message, 0, capacity));
        if (capacity < sizeof(message)) assert(message[capacity] == 0x5a);
    }
    memset(message, 0x5a, sizeof(message));
    assert(!fairladyTurnipError(fairladyBootTrace, message, 1) && message[0] == 0x5a);
    assert(!fairladyTurnipError(fairladyBootTrace, nullptr, 96));
    puts("PASS: actual Turnip RPC/CPU mapper, lease vs map errors, zero/short mapping, rollback-before-lease-drop, rollback failure retains lease, immutable first cause and bounded export");
}
