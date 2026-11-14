// GMU firmware block loader for Gen8.2.1 (canoe/A840), register-level and host-testable.
//
// gen8_gmu_load_fw() in the vendor KGSL tree walks the gmu.bin image as a flat
// list of { addr, size, type, value } headers, each optionally followed by
// `size` bytes of payload:
//
//   - size == 0 records carry no payload (core/pwr/HFI versions, prealloc and
//     persistent allocation requests) and are skipped here;
//   - payloads whose addr falls inside the ITCM VMA (0..0x4000) are written to
//     GEN8_GMU_CM3_ITCM_START (0x1b400) at a *word* offset of addr/4;
//   - payloads inside the DTCM VMA (0x10004000..0x10008000) go to
//     GEN8_GMU_CM3_DTCM_START (0x1c400) at (addr-0x10004000)/4;
//   - payloads in the DDR VMAs (GMU cache at 0x4000, noncached kernel at
//     0x60000000, external at 0xc0000000) need GMU page tables / memdesc
//     backing that this kernel does not create yet, so they are counted and
//     skipped instead of being written somewhere wrong.
//
// After the upload the GMU version block is read back from DTCM: the vendor
// reads GEN8_GMU_CM3_DTCM_START + 0xff8..0xffc for core/core_dev/pwr/pwr_dev/
// hfi. The real 21H461 gen80200_gmu.bin places 0x50030030 at 0xff8, so a
// matching readback is direct evidence that the TCM write path works. No reset
// release, no HFI, no gmu_device_start happens here.
#ifndef FAIRLADY_GMU_LOAD_SEQ_H
#define FAIRLADY_GMU_LOAD_SEQ_H

#include <stddef.h>
#include <stdint.h>

enum {
    kGmuLoadOk = 0,
    kGmuLoadNoImage = 1,
    kGmuLoadBadImage = 2,
    kGmuLoadUnknownBlock = 3,
    kGmuLoadReadbackMismatch = 4,
};

enum {
    kGmuItcmStart = 0x1b400,
    kGmuDtcmStart = 0x1c400,
    kGmuDtcmBase = 0x10004000,
    kGmuItcmBytes = 0x4000,
    kGmuDtcmBytes = 0x4000,
    kGmuCacheBase = 0x4000,
    kGmuCacheBytes = 0x1000000 - 0x4000,
    kGmuNoncachedBase = 0x60000000,
    kGmuNoncachedBytes = 0x20000000,
    kGmuExtBase = 0xc0000000,
    kGmuExtBytes = 0x20000000,
    kGmuVersionCoreWord = 0xff8,   // core, then core_dev/pwr/pwr_dev/hfi
    // GMU register numbers are word indices into the GPU register space; the
    // byte address inside the gmu@3d37000 mapping subtracts mmio_offset =
    // 0x3d37000 - 0x3d00000 = 0x37000 bytes (mainline GMU_BYTE_OFFSET).
    kGmuGpuBase = 0x03d00000,
    kGmuWindowBase = 0x03d37000,
    kGmuWindowBytes = 0x68000,
    kGmuMmioOffsetWords = 0xdc00,
};

// Data block types seen in a real image.
enum {
    kGmuBlkTypeData = 0,          // block header records carry the type field
    kGmuBlkTypeCoreVer = 2,
    kGmuBlkTypeHfiVer = 6,
    kGmuBlkTypeDataMagic = 0xefbeaddeu,   // marks payload records in this image
};

struct FairladyGmuLoadSteps {
    uint32_t blocks;        // payload blocks consumed
    uint32_t itcmWords, dtcmWords;
    uint32_t ddrBlocks, ddrBytes;
    uint32_t expectedCore;  // core version announced by the image itself
    uint32_t versionCore, versionCoreDev, versionPwr, versionPwrDev, versionHfi;
    uint32_t itcmFirst, itcmReadback;   // payload word 0 and its TCM readback
    uint32_t matched;       // bit0 ITCM readback, bit1 version core matches image
    uint32_t failed;        // block index, or 0xffffffff
    uint32_t faultAddr, faultSize;
    uint32_t tcmCheckedWords;
    int result;
};

namespace fairlady_gmu_seq {

inline uint32_t loadLe32(const uint8_t *p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}

inline bool inside(uint32_t addr, uint32_t size, uint32_t base, uint32_t span)
{
    if (addr < base) return false;
    const uint32_t delta = addr - base;
    if (delta >= span) return false;   // an address past the VMA must not wrap
    if (size == 0 || size > span - delta) return false;
    return true;
}

template <class Port>
void writeWords(Port &port, uint32_t wordOffset, const uint8_t *src, uint32_t words)
{
    for (uint32_t index = 0; index < words; index++)
        port.write(wordOffset + index, loadLe32(src + 4 * index));
}

}   // namespace fairlady_gmu_seq

template <class Port>
static int gmuLoadImage(Port &port, const uint8_t *data, size_t bytes,
                        FairladyGmuLoadSteps *steps)
{
    FairladyGmuLoadSteps &s = *steps;
    s = FairladyGmuLoadSteps();
    s.failed = 0xffffffffu;
    if (!data || bytes < 16) {
        s.result = kGmuLoadNoImage;
        return s.result;
    }
    size_t offset = 0;
    while (offset < bytes) {
        if (bytes - offset < 16) {
            s.result = kGmuLoadBadImage;
            s.failed = s.blocks;
            return s.result;
        }
        const uint8_t *header = data + offset;
        const uint32_t addr = fairlady_gmu_seq::loadLe32(header + 0);
        const uint32_t size = fairlady_gmu_seq::loadLe32(header + 4);
        const uint32_t type = fairlady_gmu_seq::loadLe32(header + 8);
        const uint32_t value = fairlady_gmu_seq::loadLe32(header + 12);
        offset += 16;
        if (size == 0) {
            if (type == kGmuBlkTypeCoreVer) s.expectedCore = value;
            continue;
        }
        // The real image carries 1- and 2-byte capability payloads. The vendor
        // loader keeps only `size >> 2` words for those, so unaligned sizes are
        // consumed but truncated, never rejected.
        if (size > bytes - offset) {
            s.result = kGmuLoadBadImage;
            s.failed = s.blocks;
            s.faultAddr = addr;
            s.faultSize = size;
            return s.result;
        }
        const uint8_t *payload = data + offset;
        s.blocks++;
        if (fairlady_gmu_seq::inside(addr, size, 0, kGmuItcmBytes)) {
            fairlady_gmu_seq::writeWords(port, kGmuItcmStart + addr / 4, payload, size / 4);
            s.itcmWords += size / 4;
            if (addr == 0) s.itcmFirst = fairlady_gmu_seq::loadLe32(payload);
        } else if (fairlady_gmu_seq::inside(addr, size, kGmuDtcmBase, kGmuDtcmBytes)) {
            fairlady_gmu_seq::writeWords(port, kGmuDtcmStart + (addr - kGmuDtcmBase) / 4,
                                         payload, size / 4);
            s.dtcmWords += size / 4;
        } else if (fairlady_gmu_seq::inside(addr, size, kGmuCacheBase, kGmuCacheBytes) ||
                   fairlady_gmu_seq::inside(addr, size, kGmuNoncachedBase, kGmuNoncachedBytes) ||
                   fairlady_gmu_seq::inside(addr, size, kGmuExtBase, kGmuExtBytes)) {
            // DDR-resident: needs GMU page tables, which do not exist yet.
            s.ddrBlocks++;
            s.ddrBytes += size;
        } else {
            s.result = kGmuLoadUnknownBlock;
            s.failed = s.blocks;
            s.faultAddr = addr;
            s.faultSize = size;
            return s.result;
        }
        offset += size;
    }
    offset = 0;
    uint32_t block = 0;
    while (offset < bytes) {
        const uint32_t address = fairlady_gmu_seq::loadLe32(data + offset);
        const uint32_t size = fairlady_gmu_seq::loadLe32(data + offset + 4);
        offset += 16;
        if (size) block++;
        uint32_t target = 0;
        if (fairlady_gmu_seq::inside(address, size, 0, kGmuItcmBytes))
            target = kGmuItcmStart + address / 4;
        else if (fairlady_gmu_seq::inside(address, size, kGmuDtcmBase, kGmuDtcmBytes))
            target = kGmuDtcmStart + (address - kGmuDtcmBase) / 4;
        if (target) {
            for (uint32_t index = 0; index < size / 4; index++) {
                if (port.read(target + index) != fairlady_gmu_seq::loadLe32(data + offset + index * 4)) {
                    s.failed = block;
                    s.faultAddr = address + index * 4;
                    s.faultSize = 4;
                    return s.result = kGmuLoadReadbackMismatch;
                }
                s.tcmCheckedWords++;
            }
        }
        offset += size;
    }
    // Read back through the same register window so a silent write failure or a
    // reset-held GMU shows up as m=0 instead of a false success.
    s.itcmReadback = port.read(kGmuItcmStart);
    s.versionCore = port.read(kGmuDtcmStart + kGmuVersionCoreWord + 0);
    s.versionCoreDev = port.read(kGmuDtcmStart + kGmuVersionCoreWord + 1);
    s.versionPwr = port.read(kGmuDtcmStart + kGmuVersionCoreWord + 2);
    s.versionPwrDev = port.read(kGmuDtcmStart + kGmuVersionCoreWord + 3);
    s.versionHfi = port.read(kGmuDtcmStart + kGmuVersionCoreWord + 4);
    if (s.itcmWords && s.itcmReadback == s.itcmFirst) s.matched |= 1u;
    if (s.expectedCore && s.versionCore == s.expectedCore) s.matched |= 2u;
    s.result = kGmuLoadOk;
    return s.result;
}

#endif
