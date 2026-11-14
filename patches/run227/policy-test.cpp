#include "PackedRoot.h"
#include "verified_root.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

extern "C" int vr_host_open(const uint8_t *, size_t, const uint8_t *, uint64_t, vr_view *);
extern "C" int vr_host_block(const vr_view *, uint64_t, const void *, size_t);

static std::vector<uint8_t> readFile(const char *path)
{
    std::ifstream stream(path, std::ios::binary);
    assert(stream);
    return {std::istreambuf_iterator<char>(stream), {}};
}

int main(int argc, char **argv)
{
    assert(argc == 4);
    const auto original = readFile(argv[1]);
    auto packed = readFile(argv[2]);
    const auto key = readFile(argv[3]);
    assert(key.size() == VR_KEY_BYTES);
    assert(fairlady_root_size(packed.data(), packed.size()) == original.size());
    std::vector<uint8_t> decoded(original.size());
    assert(fairlady_root_expand(packed.data(), packed.size(), decoded.data(), decoded.size()));
    assert(decoded == original);
    vr_view view = {};
    assert(vr_host_open(decoded.data(), decoded.size(), key.data(), 1, &view) == VR_OK);
    assert(vr_host_open(decoded.data(), decoded.size(), key.data(), view.generation + 1, &view) == VR_FORMAT);
    assert(vr_host_open(decoded.data(), decoded.size(), key.data(), 1, &view) == VR_OK);
    uint8_t zero[4096] = {};
    uint64_t verifiedZero = 0;
    for (uint64_t index = 0; index < view.block_count; index++) {
        if (vr_host_block(&view, index, zero, sizeof(zero)) == VR_OK) { verifiedZero = index + 1; break; }
    }
    assert(verifiedZero);
    zero[0] = 1;
    assert(vr_host_block(&view, verifiedZero - 1, zero, sizeof(zero)) == VR_BLOCK);
    for (size_t length : {size_t(0), size_t(543), size_t(544), size_t(567), packed.size() - 1})
        assert(!fairlady_root_size(packed.data(), length));
    assert(!fairlady_root_expand(packed.data(), packed.size(), decoded.data(), decoded.size() - 1));
    auto altered = packed;
    for (unsigned index = 0; index < 4; index++) altered[568 + index] = 0;
    assert(!fairlady_root_expand(altered.data(), altered.size(), decoded.data(), decoded.size()));
    for (unsigned index = 0; index < 4; index++) altered[568 + index] = 0xff;
    assert(!fairlady_root_expand(altered.data(), altered.size(), decoded.data(), decoded.size()));
    for (size_t offset : {size_t(0), size_t(88), size_t(160), packed.size() - 1}) {
        altered = packed; altered[offset] ^= 1;
        if (fairlady_root_expand(altered.data(), altered.size(), decoded.data(), decoded.size()))
            assert(vr_host_open(decoded.data(), decoded.size(), key.data(), 1, &view) != VR_OK);
    }
    altered = packed; altered.push_back(0);
    assert(!fairlady_root_size(altered.data(), altered.size()));
    puts("PASS: exact original signed policy restored, real RSA/SHA256 verified, block tampering, rollback, truncation, zero/overflow runs, envelope/table corruption and trailing bytes refused");
}

