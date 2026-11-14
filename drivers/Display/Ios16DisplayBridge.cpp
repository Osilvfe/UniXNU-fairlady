#include <IOKit/IOUserClient.h>
#include <libkern/libkern.h>
#include "Ios16DisplayWire.h"

static uint32_t swapCalls, swapTranslated, swapRejected, frameInfoCalls;
static int32_t swapStatus = -1, frameInfoStatus = -1;
static uint32_t firstRejected, rejectedOffset, rejectedWord;

extern "C" bool native_legacy_ios16_method(IOUserClient *client, uint32_t selector,
                                           IOExternalMethodArguments *arguments,
                                           IOReturn *result)
{
    if (!client || !arguments || !result) return false;
    IOService *provider = client->getProvider();
    if (!provider || !provider->metaCast("NativeLegacyDisplay")) return false;
    if (arguments->asyncWakePort || arguments->asyncReferenceCount ||
        arguments->structureInputDescriptor || arguments->structureOutputDescriptor) return false;
    if (selector == 5 && !arguments->scalarInputCount && !arguments->scalarOutputCount &&
        !arguments->structureOutputSize && arguments->structureInput &&
        arguments->structureInputSize == FAIRLADY_SWAP16_SIZE) {
        __atomic_add_fetch(&swapCalls, 1, __ATOMIC_RELAXED);
        unsigned char translated[FAIRLADY_SWAP17_SIZE];
        uint32_t unmapped = UINT32_MAX;
        int conversion = fairlady_swap16_translate(arguments->structureInput, arguments->structureInputSize,
                                                   translated, sizeof(translated), &unmapped);
        if (conversion) {
            __atomic_add_fetch(&swapRejected, 1, __ATOMIC_RELAXED);
            uint32_t expected = 0;
            if (__atomic_compare_exchange_n(&firstRejected, &expected, 1, false,
                                             __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
                rejectedOffset = unmapped;
                rejectedWord = 0;
                if (unmapped < FAIRLADY_SWAP16_SIZE) {
                    size_t available = FAIRLADY_SWAP16_SIZE - unmapped;
                    if (available > sizeof(rejectedWord)) available = sizeof(rejectedWord);
                    memcpy(&rejectedWord, (const unsigned char *)arguments->structureInput + unmapped, available);
                }
                __atomic_store_n(&firstRejected, 2, __ATOMIC_RELEASE);
            }
            *result = kIOReturnUnsupported;
        } else {
            IOExternalMethodArguments adapted = *arguments;
            adapted.structureInput = translated;
            adapted.structureInputSize = sizeof(translated);
            __atomic_add_fetch(&swapTranslated, 1, __ATOMIC_RELAXED);
            *result = client->externalMethod(selector, &adapted);
        }
        __atomic_store_n(&swapStatus, (int32_t)*result, __ATOMIC_RELAXED);
        return true;
    }
    if (selector == 74 && arguments->scalarInput && arguments->scalarInputCount == 1 &&
        !arguments->structureInputSize && arguments->scalarOutput && arguments->scalarOutputCount == 1 &&
        arguments->structureOutput && arguments->structureOutputSize == 64) {
        IOExternalMethodArguments adapted = *arguments;
        uint64_t scalarOutput[2] = {};
        adapted.scalarOutput = scalarOutput;
        adapted.scalarOutputCount = 2;
        __atomic_add_fetch(&frameInfoCalls, 1, __ATOMIC_RELAXED);
        *result = client->externalMethod(selector, &adapted);
        if (*result == kIOReturnSuccess) {
            arguments->scalarOutput[0] = scalarOutput[0];
            arguments->structureOutputSize = adapted.structureOutputSize;
        }
        __atomic_store_n(&frameInfoStatus, (int32_t)*result, __ATOMIC_RELAXED);
        return true;
    }
    return false;
}

extern "C" void native_legacy_wire_progress_line(unsigned line, char *buffer, size_t capacity)
{
    if (line == 0) {
        snprintf(buffer, capacity, "ABI5 n=%u map=%u reject=%u rc=%x",
                 __atomic_load_n(&swapCalls, __ATOMIC_RELAXED),
                 __atomic_load_n(&swapTranslated, __ATOMIC_RELAXED),
                 __atomic_load_n(&swapRejected, __ATOMIC_RELAXED),
                 (unsigned)__atomic_load_n(&swapStatus, __ATOMIC_RELAXED));
    } else if (line == 1) {
        if (__atomic_load_n(&firstRejected, __ATOMIC_ACQUIRE) == 2)
            snprintf(buffer, capacity, "ABI5 unknown byte=%x value=%x", rejectedOffset, rejectedWord);
        else snprintf(buffer, capacity, "ABI5 7 timestamps kept; unknown fields refused");
    } else if (line == 2) {
        snprintf(buffer, capacity, "ABI74 n=%u rc=%x; scalar out 1 -> 2",
                 __atomic_load_n(&frameInfoCalls, __ATOMIC_RELAXED),
                 (unsigned)__atomic_load_n(&frameInfoStatus, __ATOMIC_RELAXED));
    } else if (capacity) buffer[0] = 0;
}
