#include <cassert>
#include <cstdio>
#include "../Ios16DisplayBridge.cpp"

class TestClient : public IOUserClient {
public:
    unsigned calls = 0;
    IOReturn status = (IOReturn)0xe00002d5U;
    uint64_t timestamps[7] = {};
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments) override
    {
        calls++;
        if (selector == 5) {
            assert(arguments->structureInputSize == FAIRLADY_SWAP17_SIZE);
            const unsigned char *bytes = (const unsigned char *)arguments->structureInput;
            assert(bytes[0x98] == 7 && bytes[0x9c] == 19 && bytes[0x14c] == 1);
            assert(bytes[0x50] == 0 && bytes[0x508 - 1] == 0);
            assert(!memcmp(bytes, timestamps, sizeof(timestamps)));
        } else {
            assert(selector == 74 && arguments->scalarOutputCount == 2);
            arguments->scalarOutput[0] = 27;
            arguments->scalarOutput[1] = 0x1234;
            memset(arguments->structureOutput, 42, 64);
        }
        return status;
    }
};

int main()
{
    unsigned char input[FAIRLADY_SWAP16_SIZE] = {}, output[FAIRLADY_SWAP17_SIZE];
    uint32_t unmapped = 0;
    assert(fairlady_swap16_translate(input, sizeof(input), output, sizeof(output), &unmapped) == 0);
    assert(unmapped == UINT32_MAX);
    for (size_t offset = 0; offset < sizeof(input); offset++) {
        input[offset] = 0xff;
        memset(output, 0xaa, sizeof(output));
        int conversion = fairlady_swap16_translate(input, sizeof(input), output, sizeof(output), &unmapped);
        if (fairlady_swap16_mapped(offset)) {
            size_t target = offset < 0x38 ? offset : offset + 0x48;
            assert(conversion == 0 && output[target] == 0xff);
            for (size_t index = 0; index < sizeof(output); index++)
                assert(output[index] == (index == target ? 0xff : 0));
        } else {
            assert(conversion == 2 && unmapped == offset);
            for (unsigned char value : output) assert(value == 0xaa);
        }
        input[offset] = 0;
    }
    assert(fairlady_swap16_translate(nullptr, sizeof(input), output, sizeof(output), &unmapped) == 1);
    assert(fairlady_swap16_translate(input, sizeof(input) - 1, output, sizeof(output), &unmapped) == 1);
    assert(fairlady_swap16_translate(input, sizeof(input), output, sizeof(output) - 1, &unmapped) == 1);
    assert(fairlady_swap16_translate(input, sizeof(input), nullptr, sizeof(output), &unmapped) == 1);
    assert(fairlady_swap16_translate(input, sizeof(input), output, sizeof(output), nullptr) == 1);
    IOService provider;
    TestClient client;
    client.provider = &provider;
    for (size_t index = 0; index < 7; index++) client.timestamps[index] = 0x1234567800000000ULL + index;
    memcpy(input, client.timestamps, sizeof(client.timestamps));
    input[0x50] = 7; input[0x54] = 19; input[0x104] = 1;
    IOExternalMethodArguments arguments = {};
    arguments.structureInput = input;
    arguments.structureInputSize = sizeof(input);
    IOReturn result = 123;
    assert(native_legacy_ios16_method(&client, 5, &arguments, &result));
    assert(result == client.status && client.calls == 1);
    assert(arguments.structureInput == input && arguments.structureInputSize == sizeof(input));
    input[0x46b] = 0xab;
    assert(native_legacy_ios16_method(&client, 5, &arguments, &result));
    assert(result == kIOReturnUnsupported && client.calls == 1);
    assert(firstRejected == 2 && rejectedOffset == 0x46b && rejectedWord == 0xab);
    input[0x46b] = 0; input[0x38] = 1;
    assert(native_legacy_ios16_method(&client, 5, &arguments, &result));
    assert(rejectedOffset == 0x46b && client.calls == 1);
    provider.display = false;
    result = 123;
    assert(!native_legacy_ios16_method(&client, 5, &arguments, &result) && result == 123);
    provider.display = true;
    arguments.asyncWakePort = 1;
    assert(!native_legacy_ios16_method(&client, 5, &arguments, &result));
    arguments.asyncWakePort = 0; arguments.structureInputDescriptor = input;
    assert(!native_legacy_ios16_method(&client, 5, &arguments, &result));
    arguments = {};
    uint64_t scalarInput = 1, scalarOutput[2] = {0, 0xabc};
    unsigned char key[64] = {};
    arguments.scalarInput = &scalarInput; arguments.scalarInputCount = 1;
    arguments.scalarOutput = scalarOutput; arguments.scalarOutputCount = 1;
    arguments.structureOutput = key; arguments.structureOutputSize = sizeof(key);
    client.status = kIOReturnUnsupported;
    assert(native_legacy_ios16_method(&client, 74, &arguments, &result));
    assert(result == kIOReturnUnsupported && scalarOutput[0] == 0 && scalarOutput[1] == 0xabc);
    client.status = kIOReturnSuccess;
    assert(native_legacy_ios16_method(&client, 74, &arguments, &result));
    assert(result == kIOReturnSuccess && scalarOutput[0] == 27 && scalarOutput[1] == 0xabc);
    assert(arguments.scalarOutput == scalarOutput && arguments.scalarOutputCount == 1 && key[63] == 42);
    arguments.scalarOutputCount = 2;
    assert(!native_legacy_ios16_method(&client, 74, &arguments, &result));
    assert(!native_legacy_ios16_method(&client, 6, &arguments, &result));
    assert(!native_legacy_ios16_method(nullptr, 74, &arguments, &result));
    assert(!native_legacy_ios16_method(&client, 74, nullptr, &result));
    assert(!native_legacy_ios16_method(&client, 74, &arguments, nullptr));
    char line[96];
    for (unsigned index = 0; index < 9; index++) {
        native_legacy_wire_progress_line(index, line, sizeof(line));
        assert(strlen(line) < sizeof(line));
        if (index > 2) assert(!line[0]);
    }
    puts("PASS: all 1132 wire bytes classified, unknown bytes refused, exact display/shape scope, original result and output bounds retained");
}
