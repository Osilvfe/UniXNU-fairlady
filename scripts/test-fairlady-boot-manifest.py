#!/usr/bin/env python3
"""Test upstream owner boot-set publication with real manifests and synthetic IOKit."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import uuid


DOMAIN = b'VerifiedRoot.OwnerBootSet.v1\0'
ROOT_UUID = 'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7'
CACHE_UUID = '96096B28-B6DC-4BC7-9D3A-2632A0FE53F1'


def function(source, name):
    match = re.search(r'\bint\s+' + re.escape(name) + r'\s*\([^;{}]*\)\s*\{', source)
    assert match, name
    opening = source.index('{', match.start())
    depth, position = 1, opening + 1
    while depth:
        depth += (source[position] == '{') - (source[position] == '}')
        position += 1
    return source[match.start():position]


HARNESS = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <openssl/sha.h>
#include <cstdio>
typedef SHA512_CTX SHA384_CTX;
static int scenario, allocation_calls, live_data;
struct OSData {
    std::vector<uint8_t> bytes;
    unsigned references = 1;
    static OSData *withBytes(const void *data, size_t size) {
        allocation_calls++;
        if ((scenario == 7 && allocation_calls == 1) || (scenario == 8 && allocation_calls == 2)) return nullptr;
        auto result = new OSData;
        result->bytes.assign(static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + size);
        live_data++;
        return result;
    }
    void release() { assert(references); if (!--references) { live_data--; delete this; } }
};
struct IORegistryEntry {
    std::map<std::string, OSData *> properties;
    static IORegistryEntry *fromPath(const char *path, int plane);
    OSData *getProperty(const char *name) { auto found = properties.find(name); return found == properties.end() ? nullptr : found->second; }
    bool setProperty(const char *name, OSData *data) {
        assert(data && !getProperty(name));
        if ((scenario == 9 && !strcmp(name, "owner-boot-manifest-domain")) ||
            (scenario == 10 && !strcmp(name, "boot-manifest-hash"))) return false;
        data->references++;
        properties[name] = data;
        return true;
    }
    void removeProperty(const char *name) {
        auto found = properties.find(name);
        if (found != properties.end()) { found->second->release(); properties.erase(found); }
    }
    void release() {}
    void clear() { while (!properties.empty()) removeProperty(properties.begin()->first.c_str()); }
};
static IORegistryEntry chosen;
static const int gIODTPlane = 1;
IORegistryEntry *IORegistryEntry::fromPath(const char *path, int plane)
{
    assert(!strcmp(path, "/chosen") && plane == gIODTPlane);
    return scenario == 4 ? nullptr : &chosen;
}
#define OSSafeReleaseNULL(object) do { if (object) { (object)->release(); (object) = nullptr; } } while (0)
volatile int native_owner_boot_manifest_status = -1;
uint8_t native_owner_boot_manifest_hash[48];
static int native_verified_block_manifest_sha384(dev_t device, const char *uuid, uint8_t digest[48])
{
    assert(uuid && digest);
    if (device == 1) {
        assert(!strcmp(uuid, ROOT_UUID));
        if (scenario == 2) return 0;
        memcpy(digest, root_digest, 48);
    } else {
        assert(device == 2 && !strcmp(uuid, CACHE_UUID));
        if (scenario == 3) return 0;
        memcpy(digest, cache_digest, 48);
    }
    return 1;
}
static bool IOGetBootManifestHash(char *output, size_t *size)
{
    auto property = chosen.getProperty("boot-manifest-hash");
    assert(property && property->bytes.size() == 48 && *size == 48);
    memcpy(output, property->bytes.data(), 48);
    if (scenario == 11) *size = 47;
    if (scenario == 12) output[0] ^= 1;
    return true;
}
'''


CASES = r'''
int main(void)
{
    for (scenario = 0; scenario <= 12; scenario++) {
        assert(chosen.properties.empty() && !live_data);
        allocation_calls = 0;
        native_owner_boot_manifest_status = -1;
        memset(native_owner_boot_manifest_hash, 0, 48);
        if (scenario == 5 || scenario == 6) {
            const char *key = scenario == 5 ? "boot-manifest-hash" : "owner-boot-manifest-domain";
            auto original = OSData::withBytes("untrusted", 9);
            assert(chosen.setProperty(key, original));
            original->release();
        }
        int result = native_owner_publish_boot_manifest(1, ROOT_UUID, scenario == 1 ? 1 : 2, CACHE_UUID);
        int expected = scenario <= 3 ? 1 : scenario == 4 ? 2 : scenario <= 6 ? 3 : 4;
        if (!scenario) {
            assert(result && native_owner_boot_manifest_status == 0);
            assert(!memcmp(native_owner_boot_manifest_hash, expected_digest, 48));
            assert(chosen.properties.size() == 2);
            auto tag = chosen.getProperty("owner-boot-manifest-domain");
            assert(tag && tag->bytes.size() == sizeof("VerifiedRoot.OwnerBootSet.v1"));
            assert(!memcmp(tag->bytes.data(), "VerifiedRoot.OwnerBootSet.v1", tag->bytes.size()));
        } else {
            assert(!result && native_owner_boot_manifest_status == expected);
            uint8_t empty[48] = {};
            assert(!memcmp(native_owner_boot_manifest_hash, empty, 48));
            assert(chosen.properties.size() == (scenario == 5 || scenario == 6 ? 1 : 0));
        }
        chosen.clear();
        assert(!live_data);
    }
    puts("PASS: real upstream publisher, canonical digest, role/domain separation and 12 fail-closed cases");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', required=True, type=Path)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    bundle = args.tree / 'build/verified-root-fairlady-bundle'
    digests = []
    for name, expected_uuid in (('os', ROOT_UUID), ('systemos', CACHE_UUID)):
        envelope = (bundle / name / 'manifest.bin').read_bytes()
        assert envelope[:8] == b'VROOT01\0'
        assert struct.unpack_from('<II', envelope, 8) == (1, 160)
        count = struct.unpack_from('<Q', envelope, 32)[0]
        assert len(envelope) == 160 + 384 + count * 32
        assert str(uuid.UUID(bytes=envelope[40:56])).upper() == expected_uuid
        digests.append(hashlib.sha384(envelope).digest())
    expected = hashlib.sha384(DOMAIN + b'\x01' + digests[0] + b'\x02' + digests[1]).digest()
    for altered in (DOMAIN[:-1] + b'\x01' + digests[0] + b'\x02' + digests[1],
                    DOMAIN + b'\x02' + digests[0] + b'\x01' + digests[1],
                    DOMAIN + b'\x01' + digests[1] + b'\x02' + digests[0]):
        assert hashlib.sha384(altered).digest() != expected
    arrays = '#include <cstdint>\n' + ''.join(
        'static const uint8_t ' + name + '[48] = {' + ','.join(str(value) for value in digest) + '};\n'
        for name, digest in zip(('root_digest', 'cache_digest', 'expected_digest'), (*digests, expected)))
    arrays += f'#define ROOT_UUID "{ROOT_UUID}"\n#define CACHE_UUID "{CACHE_UUID}"\n'
    source = (args.tree / '.cache/xnu-work/iokit/bsddev/IOKitBSDInit.cpp').read_text()
    publisher = function(source, 'native_owner_publish_boot_manifest')
    kernel_exec = (args.tree / '.cache/xnu-work/bsd/kern/kern_exec.c').read_text()
    assert '!native_owner_publish_boot_manifest(root_device, XNU_OWNER_ROOT_VOLUME_UUID,' in kernel_exec
    assert 'selected, volume)) error = EAUTH;' in kernel_exec
    with tempfile.TemporaryDirectory(prefix='fairlady-boot-manifest-') as directory:
        path = Path(directory)
        fixture = path / 'manifest.cpp'
        executable = path / 'manifest'
        fixture.write_text(arrays + HARNESS + publisher + CASES)
        subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-deprecated-declarations',
                        '-fsanitize=address,undefined', str(fixture), '-lcrypto', '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    result = dict(domain=DOMAIN[:-1].decode(), root_manifest_sha384=digests[0].hex(),
                  cache_manifest_sha384=digests[1].hex(), expected_boot_set_sha384=expected.hex(),
                  synthetic_iokit=True, hardware_publication_observed=False, firmware_personalization=False)
    if args.report:
        args.report.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
