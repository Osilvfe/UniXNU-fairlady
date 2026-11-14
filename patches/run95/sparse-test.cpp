#include "SparseDisk.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct Operations {
    std::vector<uint8_t> buffer;
    bool fail = false;
    uint8_t *allocate() { return fail ? nullptr : static_cast<uint8_t *>(calloc(1, 4096)); }
    uint64_t read(uint64_t offset, void *destination, uint64_t bytes) {
        memcpy(destination, buffer.data() + offset, bytes);
        return bytes;
    }
    uint64_t copy(uint64_t offset, const void *source, uint64_t bytes) {
        memcpy(buffer.data() + offset, source, bytes);
        return bytes;
    }
};

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *stream = fopen(argv[1], "rb");
    assert(stream && !fseek(stream, 0, SEEK_END));
    long length = ftell(stream);
    assert(length > 0 && !fseek(stream, 0, SEEK_SET));
    std::vector<uint8_t> blob(static_cast<size_t>(length));
    assert(fread(blob.data(), 1, blob.size(), stream) == blob.size());
    fclose(stream);
    uint64_t logical = 0;
    assert(ramPackedLayout(blob.data(), blob.size(), &logical) && logical == 1024ULL * 1024 * 1024);
    RamSparseDisk disk = {static_cast<uint8_t **>(calloc(logical / 4096, sizeof(uint8_t *))), logical, 0};
    Operations operations;
    assert(ramSparseImport(disk, blob.data(), blob.size(), operations));
    assert(disk.resident > 0 && disk.resident < 1024 * 1024);
    uint64_t initial = disk.resident;
    bool no_memory = false;
    operations.buffer.assign(4096, 0xcc);
    assert(ramSparseIO(disk, false, 64 * 1024 * 1024, 4096, operations, no_memory) == 4096);
    for (uint8_t value : operations.buffer) assert(value == 0);
    assert(disk.resident == initial);
    operations.buffer.assign(8192, 0xa5);
    uint64_t offset = logical - 8192;
    assert(ramSparseIO(disk, true, offset, 8192, operations, no_memory) == 8192 && !no_memory);
    assert(disk.resident == initial + 8192);
    operations.buffer.assign(8192, 0);
    assert(ramSparseIO(disk, false, offset, 8192, operations, no_memory) == 8192);
    for (uint8_t value : operations.buffer) assert(value == 0xa5);
    operations.fail = true;
    assert(!ramSparseIO(disk, true, 128 * 1024 * 1024, 8192, operations, no_memory) && no_memory);
    assert(!ramSparseIO(disk, true, logical, 1, operations, no_memory));
    assert(!ramSparseIO(disk, false, UINT64_MAX, 8192, operations, no_memory));
    for (uint64_t index = 0; index < logical / 4096; index++) free(disk.pages[index]);
    free(disk.pages);
    puts("PASS: actual 1 GiB seed import, sparse zero holes, end-of-disk writes, allocation failures and bounds");
}
