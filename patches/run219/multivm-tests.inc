static void testResidentVm()
{
    uint32_t handles[4] = {reset(), 0, 0, 0};
    VmPort port;
    for (unsigned slot = 0; slot < 4; slot++) {
        if (slot) handles[slot] = gpuVmAllocate(gpuVm, 4);
        auto *object = gpuVmFind(gpuVm, handles[slot]);
        assert(object);
        object->generic = 1;
        object->layout = {1024, 1024, 4096, FGPU_BGRA8888, 0, FGPU_MAX_RESOURCE_BYTES};
        object->address = gpuVmAddress + slot * gpuVmStride;
        for (unsigned page = 0; page < FGPU_MAX_RESOURCE_PAGES; page++)
            object->external[page] = 0x800000 + slot * UINT64_C(0x1000000) + page * 8192;
        assert(!gpuVmChange(port, gpuVm, handles[slot], true) && gpuVmAudit(gpuVm));
        assert(gpuVm.live.tables.leaf_pages == (slot + 1) * (FGPU_MAX_RESOURCE_PAGES + 1));
        assert(published == (slot + 1) * 3 && synchronize[0] == slot + 1 && synchronize[1] == slot + 1);
        for (unsigned peer = 0; peer <= slot; peer++) {
            const auto *mapped = gpuVmFind(gpuVm, handles[peer]);
            for (unsigned page : {0U, 511U, 512U, 1023U, 1024U, 1025U})
                assert((*gpuVmLeaf(gpuVm, mapped->address + page * UINT64_C(4096)) &
                    UINT64_C(0x0000fffffffff000)) == gpuVmPagePhysical(gpuVm, *mapped, page));
        }
    }
    assert(!gpuVm.mappedHandle && !gpuVmAllocate(gpuVm, 1) && gpuVm.allocated == 65535);
    auto *gap = gpuVmLeaf(gpuVm, gpuVmAddress + gpuVmStride - 4096);
    assert(gap && !*gap); *gap = 3;
    assert(!gpuVmAudit(gpuVm)); *gap = 0;
    assert(gpuVmAudit(gpuVm));
    assert(!gpuVmChange(port, gpuVm, handles[1], false) && gpuVmFree(gpuVm, handles[1]));
    assert(gpuVmAudit(gpuVm) && gpuVm.live.tables.leaf_pages == 3 * (FGPU_MAX_RESOURCE_PAGES + 1));
    const uint32_t legacy = gpuVmAllocate(gpuVm, 4);
    assert(legacy && gpuVmChange(port, gpuVm, legacy, true) == 181 && !gpuVm.poisoned);
    assert(gpuVmFree(gpuVm, legacy));
    for (unsigned slot : {3U, 0U, 2U}) {
        assert(!gpuVmChange(port, gpuVm, handles[slot], false) && gpuVmFree(gpuVm, handles[slot]));
        assert(gpuVmAudit(gpuVm));
    }
    assert(!gpuVm.live.tables.leaf_pages && !gpuVm.allocated && gpuVm.syncs == 16);
    for (unsigned fault : {1U, 2U, 3U, 4U, 6U}) {
        handles[0] = reset();
        auto *first = gpuVmFind(gpuVm, handles[0]);
        first->generic = 1; first->address = gpuVmAddress;
        first->layout = {1024, 1024, 4096, FGPU_BGRA8888, 0, FGPU_MAX_RESOURCE_BYTES};
        for (unsigned page = 0; page < FGPU_MAX_RESOURCE_PAGES; page++) first->external[page] = 0x800000 + page * 8192;
        assert(!gpuVmChange(port, gpuVm, handles[0], true));
        handles[1] = gpuVmAllocate(gpuVm, 4);
        auto *second = gpuVmFind(gpuVm, handles[1]);
        second->generic = 1; second->address = gpuVmAddress + gpuVmStride; second->layout = first->layout;
        for (unsigned page = 0; page < FGPU_MAX_RESOURCE_PAGES; page++) second->external[page] = 0x1800000 + page * 8192;
        mode = fault;
        VmPort failing;
        assert(gpuVmChange(failing, gpuVm, handles[1], true) != 0);
        assert(gpuVm.poisoned && gpuVm.live.poisoned && first->mapped);
        assert(!gpuVmFree(gpuVm, handles[0]) && !gpuVmFree(gpuVm, handles[1]) && gpuVm.allocated == 255);
        assert(smmu.registers[0xc00] == gpuSmmuBlockedRoute && smmu.registers[0xc04] == gpuSmmuBlockedRoute);
    }
    puts("PASS: multi-resident update failures keep both peer resources and mappings on both TLB, halt/resume and publication corruption failures without reset");
    puts("PASS: actual VmPort 64MiB/34-page graph, four resident 1025-page resources, all three L3 publications, dual CB sync, stable distinct IOVAs, cross-2MiB boundaries, private fences, gap/stale PTE audit, middle/out-of-order free and legacy overlap rejection");
}

