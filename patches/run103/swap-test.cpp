#include <cassert>
#include <cstring>
#include <cstdio>
#include "DisplayTrace.h"
#include "SwapPathTrace.h"
using IOReturn = int;
enum { kIPCLockNone, kIPCLockRead, kIPCLockWrite };
struct IOExternalMethodArguments { unsigned marker; };
struct IOExternalMethodArgumentsOpaque {};
static DisplayTrace clientTrace;
static DisplaySwapTrace swapTrace = {0, 0, 0, 0, 0, 0, -1, -1};
static uint64_t clientIds[8];
extern "C" {
volatile uint32_t native_legacy_rpc_calls, native_legacy_rpc_selector;
volatile uint32_t native_legacy_swap_validation_calls, native_legacy_swap_validation_reason;
volatile int native_legacy_rpc_status = -1;
}
static int proc_selfpid() { return 77; }
class IOService {
public:
    bool display = false;
    void *metaCast(const char *name) {
        assert(!strcmp(name, "NativeLegacyDisplay")); return display ? this : nullptr;
    }
};
class IOUserClient {
public:
    bool defaultLocking = true, defaultLockingSingleThreadExternalMethod = false, uc2022 = false;
    IOService *provider = nullptr;
    unsigned calls = 0, locks = 0, unlocks = 0;
    int result = (int)0xe00002c2;
    IOService *getProvider() { return provider; }
    uint64_t getRegistryEntryID() { return 123; }
    void ipcEnter(int lock) { assert(lock == kIPCLockRead); locks++; }
    void ipcExit(int lock) { assert(lock == kIPCLockRead); unlocks++; }
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments) {
        assert(selector == 5 && arguments->marker == 42); calls++; return result;
    }
    IOReturn callExternalMethod(uint32_t, IOExternalMethodArguments *);
};
class IOUserClient2022 : public IOUserClient {
public:
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArgumentsOpaque *arguments) {
        return IOUserClient::externalMethod(selector, reinterpret_cast<IOExternalMethodArguments *>(arguments));
    }
};
@OBSERVERS@
@WRAPPER@
@WIRE@
int main()
{
    IOService display, unrelated;
    display.display = true;
    IOUserClient client; client.provider = &display;
    char line[128];
    native_legacy_wire_progress_line(0, line, sizeof(line));
    assert(!strcmp(line, "SW5 c/l/d/e=0/0/0/0 rc=NA/NA V=0/0 why=0"));
    native_legacy_rpc_observed(&client, 50, (int)0xe00002c7);
    assert(!swapTrace.endpoints && !swapTrace.entered);
    native_legacy_rpc_observed(&client, 5, (int)0xe00002c1);
    assert(swapTrace.endpoints == 1 && !swapTrace.entered && swapTrace.endpoint_status == (int)0xe00002c1);
    IOExternalMethodArguments arguments = {42};
    for (unsigned pass = 0; pass < 2; pass++) {
        client.result = pass ? 0 : (int)0xe00002c2;
        int result = client.callExternalMethod(5, &arguments);
        assert(result == client.result && arguments.marker == 42);
        native_legacy_rpc_observed(&client, 5, result);
        assert(swapTrace.entered == pass + 1 && swapTrace.locked == pass + 1 && swapTrace.dispatched == pass + 1);
        assert(swapTrace.endpoints == pass + 2 && swapTrace.method_status == result && swapTrace.endpoint_status == result);
        assert(client.locks == client.unlocks && client.calls == pass + 1);
    }
    native_legacy_swap_validation_observed(false, 7, nullptr, nullptr);
    native_legacy_swap_validation_observed(true, 0, nullptr, nullptr);
    native_legacy_wire_progress_line(0, line, sizeof(line));
    assert(!strcmp(line, "SW5 c/l/d/e=2/2/2/3 rc=0/0 V=1/2 why=0"));
    assert(strlen(line) < 96 && native_legacy_swap_validation_calls == 2);
    client.provider = &unrelated;
    assert(!native_legacy_userclient_enter(&client, 0, 5));
    native_legacy_rpc_observed(&client, 5, 0);
    assert(swapTrace.entered == 2 && swapTrace.endpoints == 3);
    client.provider = &display;
    unsigned token = native_legacy_userclient_enter(&client, 1, 5);
    native_legacy_userclient_step(token, 2, -1);
    native_legacy_userclient_step(token, 3, 0);
    native_legacy_userclient_step(token, 4, 0);
    assert(swapTrace.entered == 2 && swapTrace.dispatched == 2);
    native_legacy_userclient_step(0, 3, 0);
    native_legacy_userclient_step(DISPLAY_TRACE_SLOTS + 1, 3, 0);
    native_legacy_wire_progress_line(0, line, 1); assert(!line[0]);
    native_legacy_wire_progress_line(2, nullptr, 0);
    puts("PASS: actual wrapper and adapter SwapEnd counters, lock/dispatch phases, filter refusal, unchanged errors and bounded native17 wire row");
}
