#pragma once
static bool gpuCompositionGuards(const FairladyGpuBo &object, uint32_t stamp)
{
    if (!object.generic || !object.mapped || gpuVm.poisoned || object.references == UINT32_MAX) return false;
    const volatile uint32_t *words = object.owned ? ownedBuffers[&object - gpuVm.objects].host : nullptr;
    const auto &imported = surfaceImports[&object - gpuVm.objects];
    for (uint64_t word = 0; word < object.layout.bytes / 4; word++) {
        if (fgpuPixelCoordinates(&object.layout, word, nullptr, nullptr)) continue;
        const uint32_t value = object.owned ? words[word] : imported.aliases[word / 1024][word % 1024];
        if (value != object.initialColor) return false;
    }
    const auto *privateWords = gpuVm.host + object.first * 1024;
    for (unsigned word = 0; word < 4096; word++)
        if (privateWords[word] != (word == 2048 ? stamp : 0)) return false;
    return true;
}

static uint64_t gpuCompositionDigest(const FairladyGpuBo &object, bool *premultiplied)
{
    const auto &imported = surfaceImports[&object - gpuVm.objects];
    uint64_t digest = UINT64_C(14695981039346656037);
    *premultiplied = true;
    for (uint64_t word = 0; word < object.layout.bytes / 4; word++) {
        const uint32_t value = imported.aliases[word / 1024][word % 1024];
        digest = (digest ^ value) * UINT64_C(1099511628211);
        if (fgpuPixelCoordinates(&object.layout, word, nullptr, nullptr))
            for (unsigned shift = 0; shift < 24; shift += 8)
                if (((value >> shift) & 255) > (value >> 24)) *premultiplied = false;
    }
    return digest;
}

static bool gpuCompositionSourceValid(const FairladyGpuBo &object)
{
    if (!object.source || object.owned || object.composed ||
        !FairladyGpuTaskImportSync(surfaceImports[&object - gpuVm.objects]) || !gpuCompositionGuards(object, 0)) return false;
    bool premultiplied = false;
    return gpuCompositionDigest(object, &premultiplied) == object.digest && premultiplied;
}

bool FairladyGpuSourceCommit(uint32_t handle)
{
    auto *object = gpuVmFind(gpuVm, handle);
    if (!object || object->source || object->composed || object->owned || object->references ||
        !object->generic || !object->mapped || gpuVm.poisoned ||
        !FairladyGpuTaskImportSync(surfaceImports[object - gpuVm.objects]) || !gpuCompositionGuards(*object, 0)) return false;
    bool premultiplied = false;
    const uint64_t digest = gpuCompositionDigest(*object, &premultiplied);
    if (!premultiplied) return false;
    object->source = 1; object->digest = digest;
    return true;
}

bool FairladyGpuCompositionDescribe(uint32_t handle, FgpuLayout *layout)
{
    const auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !layout || !object->generic || !object->mapped || gpuVm.poisoned) return false;
    *layout = object->layout;
    return true;
}

bool FairladyGpuCompositionSources(const FgpuCompose &scene)
{
    if (!scene.count || scene.count > 4) return false;
    for (unsigned index = 0; index < scene.count; index++) {
        bool repeated = false;
        for (unsigned previous = 0; previous < index; previous++)
            repeated |= scene.layers[previous].source == scene.layers[index].source;
        if (repeated) continue;
        const auto *source = gpuVmFind(gpuVm, scene.layers[index].source);
        if (!source || !gpuCompositionSourceValid(*source)) return false;
    }
    return true;
}

static uint32_t gpuCompositionWord(const FairladyGpuBo &object, uint64_t word)
{
    uint32_t horizontal = 0, vertical = 0;
    if (!fgpuPixelCoordinates(&object.layout, word, &horizontal, &vertical)) return object.initialColor;
    uint32_t result = 0;
    for (unsigned index = 0; index < object.composition.count; index++) {
        const auto &layer = object.composition.layers[index];
        if (horizontal < layer.x || vertical < layer.y || horizontal - layer.x >= layer.width || vertical - layer.y >= layer.height) continue;
        const auto *source = gpuVmFind(gpuVm, layer.source);
        const auto &imported = surfaceImports[source - gpuVm.objects];
        const uint64_t sourceWord = source->layout.offset / 4 +
            uint64_t(layer.sourceY + vertical - layer.y) * (source->layout.rowBytes / 4) + layer.sourceX + horizontal - layer.x;
        const uint32_t value = imported.aliases[sourceWord / 1024][sourceWord % 1024];
        result = layer.mode == FGPU_LAYER_OVER ? fgpuOver(value, result) : value;
    }
    return result;
}

static bool gpuCompositionLedger(const FairladyGpuBo &object, uint32_t stamp)
{
    if (!object.composed || !object.owned || !FairladyGpuCompositionSources(object.composition) ||
        !gpuCompositionGuards(object, stamp)) return false;
    const auto &owned = ownedBuffers[&object - gpuVm.objects];
    if (!owned.descriptor || !owned.prepared || owned.quarantined) return false;
    for (uint64_t word = 0; word < object.layout.bytes / 4; word++)
        if (!fgpuCompositePixelEqual(owned.host[word], gpuCompositionWord(object, word),
            fgpuPixelCoordinates(&object.layout, word, nullptr, nullptr) ? object.composition.count - 1 : 0)) return false;
    return true;
}

bool FairladyGpuCompositionAccept(uint32_t handle, const FgpuCompose &scene, uint32_t stamp)
{
    auto *object = gpuVmFind(gpuVm, handle);
    if (!object || !object->owned || !object->mapped || !scene.count || scene.count > 4 || gpuVm.poisoned) return false;
    object->composition = scene; object->composed = 1; object->readStamp = 0;
    return gpuCompositionLedger(*object, stamp);
}

