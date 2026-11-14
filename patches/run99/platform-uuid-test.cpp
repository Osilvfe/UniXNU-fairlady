#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <openssl/sha.h>
#include <uuid/uuid.h>

using uuid_string_t = char[37];
using SHA1_CTX = SHA_CTX;
#define SHA1Init SHA1_Init
#define SHA1Update SHA1_Update
#define SHA1Final SHA1_Final
#undef __x86_64__

struct OSObject { virtual ~OSObject() = default; };
struct OSData : OSObject {
    std::vector<uint8_t> bytes;
    unsigned getLength() const { return bytes.size(); }
    void *getBytesNoCopy() { return bytes.data(); }
};
struct OSString : OSObject {
    std::string value;
    static OSString *withCString(const char *text) {
        auto *result = new OSString;
        result->value = text;
        return result;
    }
    void release() { delete this; }
};
static constexpr const char *kIOPlatformUUIDKey = "IOPlatformUUID";
static bool gIOPlatformUUIDAndSerialDone;
static int gIODTPlane;
static bool chosen_present = true;
struct IORegistryEntry {
    std::map<std::string, OSObject *> properties;
    unsigned releases = 0;
    static IORegistryEntry chosen;
    static IORegistryEntry *fromPath(const char *path, int) {
        assert(!strcmp(path, "/chosen"));
        return chosen_present ? &chosen : nullptr;
    }
    OSObject *getProperty(const char *key) { return properties[key]; }
    void release() { ++releases; }
};
IORegistryEntry IORegistryEntry::chosen;
#define OSDynamicCast(type, value) dynamic_cast<type *>(value)
struct IOPlatformExpertDevice {
    std::string published;
    void setProperty(const char *key, OSString *value) {
        assert(!strcmp(key, kIOPlatformUUIDKey));
        published = value->value;
    }
    void generatePlatformUUID(void);
};

@PLATFORM_UUID_FUNCTION@

int main()
{
    OSData unique, chip;
    unique.bytes = {1, 0, 0, 0, 0, 0, 0x70, 0x15};
    chip.bytes = {0x50, 0x88, 0, 0};
    IORegistryEntry::chosen.properties = {{"unique-chip-id", &unique}, {"chip-id", &chip}};
    IOPlatformExpertDevice device;
    device.generatePlatformUUID();
    assert(gIOPlatformUUIDAndSerialDone && device.published == "@EXPECTED_UUID@");
    assert(IORegistryEntry::chosen.releases == 1);
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
        gIOPlatformUUIDAndSerialDone = false;
        device.published.clear();
        chosen_present = scenario != 0;
        unique.bytes.resize(scenario == 1 ? 7 : 8);
        chip.bytes.resize(scenario == 2 ? 3 : 4);
        IORegistryEntry::chosen.properties["unique-chip-id"] = scenario == 3 ? nullptr : &unique;
        device.generatePlatformUUID();
        assert(!gIOPlatformUUIDAndSerialDone && device.published.empty());
    }
}
