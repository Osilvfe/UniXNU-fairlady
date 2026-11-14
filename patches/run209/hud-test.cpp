#include <cassert>
#include <cstdio>
#include <cstring>
#include "GpuUser.h"

@FORMAT@

int main()
{
    FairladyGpuUserStatus user = {};
    user.stage = 5; user.opens = 1; user.fills = user.reads = 16;
    user.imports = 2; user.surfaceFills = user.submits = user.waits = 8;
    user.finished = 1;
    char text[160];
    formatGpuUser(text, sizeof(text), user, 8, 1, 21, 0, 0, 4, 0);
    assert(!strcmp(text, "GPUUSR s=5/0 c=1 n=16/16 i=2/8 b=8/8 v=8/1 ok=1 p=0 e=0 u=21/0 r=0 x=4/0"));
    assert(strlen(text) <= 80);
    user.batchIbs = 20; user.commandsCreated = user.commandsFreed = 10;
    user.gpuCommandsPublished = user.gpuCommandsFreed = 10; user.gpuCommandIbs = 20;
    formatGpuUser(text, sizeof(text), user, 8, 1, 21, 0, 0, 4, 0);
    assert(strstr(text, "g=10/20/10") && strlen(text) <= 80);
    user.resourcesCreated = user.resourcesFreed = 4; user.rendered = user.renderWaits = 12;
    user.gpuCommandsPublished = user.gpuCommandsFreed = 26; user.gpuCommandIbs = 44;
    user.cpuMaps = 2; user.residentPeak = 4;
    formatGpuUser(text, sizeof(text), user, 20, 1, 48, 0, 0, 4, 0);
    assert(strstr(text, "L=4/4 R=12/12 g=26/44/26 m=2 a=4 v=20/1") && strlen(text) <= 80);
    user.composed = user.composeWaits = 4; user.resourcesCreated = user.resourcesFreed = 7;
    user.gpuCommandsPublished = user.gpuCommandsFreed = 36; user.gpuCommandIbs = 54; user.cpuMaps = 3;
    formatGpuUser(text, sizeof(text), user, 24, 1, 57, 0, 0, 4, 0);
    assert(strstr(text, "C=4/4 L=7/7 g=36/54/36 v=24/1 m=3 a=4") && strlen(text) <= 80);
    user.poisoned = 1; user.finished = 0;
    user.detail = 212; user.fills = user.reads = 8;
    user.surfaceFills = user.submits = user.waits = 0;
    for (unsigned reason = 1; reason <= 6; reason++) {
        user.idleReason = reason; user.idleAo = UINT32_MAX; user.observedFence = 0x47330009;
        formatGpuUser(text, sizeof(text), user, 0, 0, 34, 0xe00002bc, 0, 4, 0);
        assert(strlen(text) <= 80);
        assert(strstr(text, "GPUUSR e=212 z=") && strstr(text, "/ffffffff/47330009"));
        assert(strstr(text, "n=8/8 i=2/0 b=0/0 p=1 u=34/e00002bc"));
    }
    char bounded[16]; memset(bounded, 'Q', sizeof(bounded));
    formatGpuUser(bounded + 4, 1, user, 0, 0, 34, 0, 0, 4, 0);
    assert(!bounded[4]);
    for (unsigned index = 0; index < sizeof(bounded); index++) if (index != 4) assert(bounded[index] == 'Q');
    puts("PASS: actual production GPUUSR formatter: success and all idle/fence failure branches fit 80 HUD columns; bounded output preserves guards");
}

