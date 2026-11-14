#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>

using UInt32 = uint32_t;
using task_t = void *;
using IOReturn = int32_t;
constexpr IOReturn kIOReturnSuccess = 0;
constexpr IOReturn kIOReturnBadArgument = -1;
constexpr IOReturn kIOReturnUnsupported = -2;
constexpr IOReturn kIOReturnNotPrivileged = -3;
constexpr IOReturn kIOReturnNoMemory = -4;
constexpr IOReturn kIOReturnError = -5;
constexpr IOReturn kIOReturnNotReady = -6;
inline bool testServiceStarts = true;
inline bool testClientInitializes = true;
inline bool testClientAttaches = true;
inline bool testClientStarts = true;
inline bool testPropertySucceeds = true;
inline unsigned testLiveClients;
inline unsigned testDetaches;
inline unsigned testRegistrations;
inline bool testHardwareAvailable = true;
inline bool testMonitoringEnabled = true;
inline bool testHardwarePMUAvailable = true;
inline bool testPMUPrimaryIsNumber;
inline uint64_t testPMUPrimary;
inline unsigned testPMUPrimaryBits;
inline std::string testSandboxGrant;

#define OSDeclareDefaultStructors(className)
#define OSDefineMetaClassAndStructors(className, superclassName)

class OSObject {
public:
    virtual ~OSObject() = default;
    void release() { delete this; }
};

#define OSDynamicCast(className, object) dynamic_cast<className *>(object)
class OSDictionary : public OSObject {
    std::map<std::string, OSObject *> objects;
public:
    unsigned getCount() const { return objects.size(); }
    OSObject *getObject(const char *name) { return objects.count(name) ? objects[name] : nullptr; }
    void setObject(const char *name, OSObject *value) { objects[name] = value; }
};
class IOUserClient;
class IOService : public OSObject {
public:
    virtual bool start(IOService *) { return testServiceStarts; }
    virtual void stop(IOService *) {}
    void setName(const char *) {}
    bool setProperty(const char *name, bool value) {
        if (!std::strcmp(name, "HardwareWatchdogAvailable")) testHardwareAvailable = value;
        if (!std::strcmp(name, "HardwarePMUAvailable")) testHardwarePMUAvailable = value;
        if (!std::strcmp(name, "UserspaceMonitoringEnabled")) testMonitoringEnabled = value;
        if (!std::strcmp(name, "IOPMUPrimary")) {
            testPMUPrimary = value;
            testPMUPrimaryIsNumber = false;
        }
        return testPropertySucceeds;
    }
    bool setProperty(const char *name, uint64_t value, unsigned bits) {
        if (!std::strcmp(name, "IOPMUPrimary")) {
            testPMUPrimary = value;
            testPMUPrimaryBits = bits;
            testPMUPrimaryIsNumber = true;
        }
        return testPropertySucceeds;
    }
    bool setProperty(const char *, OSObject *) { return testPropertySucceeds; }
    bool setProperty(const char *name, const char *value) {
        if (!std::strcmp(name, "NativeSandboxGrantProcess")) testSandboxGrant = value;
        return testPropertySucceeds;
    }
    virtual IOReturn setProperties(OSObject *) { return kIOReturnUnsupported; }
    void registerService() { ++testRegistrations; }
    virtual IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **) {
        return kIOReturnUnsupported;
    }
    virtual IOReturn newUserClient(task_t, void *, UInt32, IOUserClient **) {
        return kIOReturnUnsupported;
    }
};
