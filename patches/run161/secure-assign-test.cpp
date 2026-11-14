#include "GpuSecureAssign.h"
#include "../run160/GmuServices.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>

using namespace fairlady_gpu_secure;

static uint64_t read64(const Packet &packet, unsigned offset)
{
    uint64_t value = 0;
    for (unsigned index = 0; index < 8; index++) value |= uint64_t(packet.bytes[offset + index]) << (8 * index);
    return value;
}

struct Reply {
    uint64_t status, result, resume;
};

struct Port {
    bool isolated = true, quiescent = true, published = true;
    unsigned publishCount = 0, delays = 0, queries = 0, transfers = 0;
    uint64_t activeFunction = 0;
    std::vector<Reply> replies;
    std::vector<std::vector<uint64_t>> calls;
    Region *observed = nullptr;

    bool ownsIsolatedRegion(const Region &) { return isolated; }
    bool dmaQuiescent(const Region &) { return quiescent; }
    bool publishMetadata(const Packet &, uint64_t) { publishCount++; return published; }
    void delayMilliseconds(unsigned milliseconds)
    {
        assert(milliseconds == 30);
        delays++;
    }
    void smc(uint64_t registers[8])
    {
        calls.emplace_back(registers, registers + 8);
        if (registers[0] != 1) activeFunction = registers[0];
        if (activeFunction == availableFunction) {
            assert(registers[1] == 1 && registers[2] == 0x02000c16);
            queries++;
        } else {
            assert(observed && observed->owner == Owner::Unknown && publishCount == 1);
            transfers++;
        }
        const Reply reply = replies.empty() ? Reply{0, 0, 0} : replies.front();
        if (!replies.empty()) replies.erase(replies.begin());
        registers[0] = reply.status;
        registers[1] = reply.result;
        registers[2] = 0xdead;
        registers[3] = 0xbeef;
        registers[4] = 0xface;
        registers[5] = 0xbad;
        registers[6] = reply.resume;
    }
};

static void codec()
{
    Region region = {UINT64_C(0x980000000), 0x13f000, Purpose::ContextRecord, Owner::Hlos};
    const uint64_t metadataPhysical = UINT64_C(0xa00000000);
    Packet packet;
    uint64_t registers[8];
    assert(encode(region, false, metadataPhysical, packet, registers));
    const uint64_t expected[8] = {0x42000c16, 0x1117, 0xa00000040, 16, 0xa00000000, 0xa000000c0, 0, 0};
    assert(!memcmp(registers, expected, sizeof(expected)));
    assert(read64(packet, 0) == 3 && read64(packet, 64) == 0x980000000);
    assert(read64(packet, 72) == 0x13f000 && read64(packet, 128) == UINT64_C(0x60000000a));
    assert(read64(packet, 136) == 0 && read64(packet, 144) == 0);
    assert(read64(packet, 192) == 4 && read64(packet, 200) == 0xa00000080 && read64(packet, 208) == 24);
    for (unsigned offset = 216; offset < metadataBytes; offset++) assert(packet.bytes[offset] == 0);
    region.purpose = Purpose::PageTable;
    region.bytes = 4096;
    assert(encode(region, false, metadataPhysical, packet, registers));
    assert(read64(packet, 128) == UINT64_C(0x600000003));
    assert(read64(packet, 152) == UINT64_C(0x40000000a));
    assert(read64(packet, 160) == 0 && read64(packet, 168) == 0 && read64(packet, 208) == 48);
    region.owner = Owner::SharedTable;
    assert(encode(region, true, metadataPhysical, packet, registers));
    assert(read64(packet, 0) == UINT64_C(0xa00000003));
    assert(read64(packet, 128) == UINT64_C(0x700000003));
    assert(read64(packet, 192) == 8 && read64(packet, 208) == 24);
    region.purpose = Purpose::ContextRecord;
    region.owner = Owner::Pixel;
    assert(encode(region, true, metadataPhysical, packet, registers));
    assert(read64(packet, 0) == 10 && read64(packet, 192) == 4);
    assert(read64(packet, 128) == UINT64_C(0x700000003));
    assert(!encode(region, true, metadataPhysical, packet, nullptr));
}

static void invalidInputs()
{
    const Region valid = {0x980000000, 0x13f000, Purpose::ContextRecord, Owner::Hlos};
    const uint64_t metadataPhysical = 0xa00000000;
    for (unsigned invalid = 0; invalid < 15; invalid++) {
        Region region = valid;
        uint64_t metadata = metadataPhysical;
        switch (invalid) {
        case 0: region.physical = 0; break;
        case 1: region.physical++; break;
        case 2: region.bytes = 0; break;
        case 3: region.bytes++; break;
        case 4: region.bytes = 0x201000; break;
        case 5: region.physical = physicalLimit; break;
        case 6: region.physical = physicalLimit - 4096; break;
        case 7: metadata = 0; break;
        case 8: metadata++; break;
        case 9: metadata = physicalLimit - 64; break;
        case 10: metadata = region.physical; break;
        case 11: metadata = region.physical + region.bytes - 64; break;
        case 12: region.purpose = static_cast<Purpose>(99); break;
        case 13: region.owner = Owner::Pixel; break;
        case 14: region.owner = Owner::Unknown; break;
        }
        const Owner originalOwner = region.owner;
        Port port;
        Workspace workspace = {{}, metadata, false};
        TransferReport report;
        assert(transfer(port, region, false, workspace, report) == Result::Invalid);
        assert(port.calls.empty() && port.publishCount == 0 && region.owner == originalOwner);
        assert(!report.ownershipAttempted);
    }
    for (Purpose purpose : {Purpose::ContextRecord, Purpose::PageTable}) {
        for (Owner owner : {Owner::Hlos, Owner::Pixel, Owner::SharedTable, Owner::Unknown}) {
            Region region = valid;
            region.purpose = purpose;
            region.owner = owner;
            assert(validRegion(region, false) == (owner == Owner::Hlos));
            assert(validRegion(region, true) ==
                (owner == (purpose == Purpose::PageTable ? Owner::SharedTable : Owner::Pixel)));
        }
    }
}

static void preflight()
{
    for (unsigned failure = 0; failure < 5; failure++) {
        Region region = {0x980000000, 4096, Purpose::PageTable, Owner::Hlos};
        Port port;
        port.observed = &region;
        port.replies = {{0, 1, 0}, {0, 0, 0}};
        if (failure == 0) port.isolated = false;
        if (failure == 1) port.quiescent = false;
        if (failure == 2) port.replies[0].result = 0;
        if (failure == 3) port.replies[0].status = uint64_t(-1);
        if (failure == 4) port.published = false;
        Workspace workspace = {{}, 0xa00000000, false};
        TransferReport report;
        const Result result = transfer(port, region, false, workspace, report);
        assert(result == (failure < 2 ? Result::NotReady :
            failure < 4 ? Result::Unavailable : Result::PublishFailed));
        assert(port.transfers == 0 && !report.ownershipAttempted && region.owner == Owner::Hlos);
    }
}

static void lifecycle()
{
    for (Purpose purpose : {Purpose::ContextRecord, Purpose::PageTable}) {
        for (uint64_t bytes : {UINT64_C(4096), UINT64_C(16384), UINT64_C(0x13f000), UINT64_C(0x200000)}) {
            Region region = {0x980000000, bytes, purpose, Owner::Hlos};
            for (bool reclaim : {false, true}) {
                Port port;
                port.observed = &region;
                port.replies = {{0, 1, 0}, {0, 0, 0}};
                Workspace workspace = {{}, 0xa00000000, false};
                TransferReport report;
                assert(transfer(port, region, reclaim, workspace, report) == Result::Success);
                assert(port.queries == 1 && port.transfers == 1 && report.ownershipAttempted);
                assert(!report.targetQuarantined && !report.metadataRetained);
                assert(region.owner == (reclaim ? Owner::Hlos :
                    purpose == Purpose::PageTable ? Owner::SharedTable : Owner::Pixel));
            }
        }
    }
}

static void errorsAndResume()
{
    for (unsigned failure = 0; failure < 8; failure++) {
        Region region = {0x980000000, 4096, Purpose::PageTable, Owner::Hlos};
        Port port;
        port.observed = &region;
        port.replies = {{0, 1, 0}};
        if (failure == 0) port.replies.push_back({0, uint64_t(-11), 0});
        if (failure == 1) port.replies.push_back({uint64_t(-1), 0, 0});
        if (failure == 2) port.replies.push_back({2, 0x42, 0});
        if (failure == 3) port.replies.push_back({3, 0x42, 0});
        if (failure == 4) port.replies.insert(port.replies.end(), 64, Reply{1, 0, 0xabc});
        if (failure == 5) port.replies.insert(port.replies.end(), 21, Reply{uint64_t(-12), 0, 0});
        if (failure == 6) port.replies = {{0, 1, 0}, {1, 0, 0xabc}, {uint64_t(-1), 0, 0}};
        if (failure == 7) port.replies = {{0, 1, 0}, {uint64_t(-12), 0, 0}, {1, 0, 0xabc}, {0, 0, 0}};
        Workspace workspace = {{}, 0xa00000000, false};
        TransferReport report;
        const Result result = transfer(port, region, false, workspace, report);
        if (failure == 7) {
            assert(result == Result::Success && region.owner == Owner::SharedTable);
            assert(report.assignment.busyRetries == 1 && port.delays == 1);
            assert(report.assignment.interrupted == 1 && report.assignment.calls == 3);
        } else {
            assert(result == Result::Uncertain && region.owner == Owner::Unknown && report.targetQuarantined);
            assert(report.metadataRetained == (failure >= 2 && failure <= 5));
            const size_t before = port.calls.size();
            const Packet saved = workspace.packet;
            assert(transfer(port, region, false, workspace, report) ==
                (workspace.retained ? Result::NotReady : Result::Invalid));
            assert(port.calls.size() == before && region.owner == Owner::Unknown);
            assert(report.targetQuarantined && report.metadataRetained == workspace.retained);
            assert(!memcmp(saved.bytes, workspace.packet.bytes, sizeof(saved.bytes)));
            Region another = {0x990000000, 4096, Purpose::PageTable, Owner::Hlos};
            if (workspace.retained) {
                assert(transfer(port, another, false, workspace, report) == Result::NotReady);
                assert(another.owner == Owner::Hlos && port.calls.size() == before);
                assert(!memcmp(saved.bytes, workspace.packet.bytes, sizeof(saved.bytes)));
            }
        }
        if (failure == 4) assert(port.transfers == 64);
        if (failure == 5) assert(port.delays == 20 && port.transfers == 21);
        if (failure >= 6) {
            const auto &initial = port.calls[1];
            const auto &resume = port.calls.back();
            assert(resume[0] == 1 && resume[6] == 0xabc);
            for (unsigned index = 1; index <= 5; index++) assert(initial[index] == resume[index]);
        }
    }
}

static void queryResumeAndReclaimFailure()
{
    Region region = {0x980000000, 4096, Purpose::PageTable, Owner::Hlos};
    Port port;
    port.observed = &region;
    port.replies = {{uint64_t(-12), 0, 0}, {1, 0, 0x123}, {0, 1, 0}, {0, 0, 0}};
    Workspace workspace = {{}, 0xa00000000, false};
    TransferReport report;
    assert(transfer(port, region, false, workspace, report) == Result::Success);
    assert(report.query.calls == 3 && report.query.interrupted == 1 && report.query.busyRetries == 1);
    assert(port.calls[2][0] == 1 && port.calls[2][6] == 0x123);
    for (unsigned index = 1; index <= 5; index++) assert(port.calls[0][index] == port.calls[2][index]);
    for (Purpose purpose : {Purpose::ContextRecord, Purpose::PageTable}) {
        region.purpose = purpose;
        region.owner = purpose == Purpose::PageTable ? Owner::SharedTable : Owner::Pixel;
        Port reclaim;
        reclaim.observed = &region;
        reclaim.replies = {{0, 1, 0}, {0, uint64_t(-99), 0}};
        assert(transfer(reclaim, region, true, workspace, report) == Result::Uncertain);
        assert(region.owner == Owner::Unknown && report.targetQuarantined);
        assert(report.assignment.completed && !report.metadataRetained);
    }
}

int main()
{
    codec();
    invalidInputs();
    preflight();
    lifecycle();
    errorsAndResume();
    queryResumeAndReclaimFailure();
    const FairladyGmuMemRequest protectedCsw = {0, 0x1007, 5, 0, 0, 0, 0x13f000, 0};
    assert(gmuServiceValidate(protectedCsw) == 90);
    puts("PASS: exact SCM64 spill/ACL bytes, distinct secure-data/shared-table ownership, preflight, bounded busy/resume and uncertain-memory quarantine; Run160 secure refusal unchanged");
}
