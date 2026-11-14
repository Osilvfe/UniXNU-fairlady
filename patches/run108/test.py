import json
from pathlib import Path
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run108'


def main():
    (CURRENT / 'analysis/host-tests.json').unlink(missing_ok=True)
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    with tempfile.TemporaryDirectory(prefix='fairlady-run108-') as temporary:
        directory = Path(temporary)
        flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES),
                 '-I' + str(DEVICE / 'patches/run107')]
        execute(directory, 'platform', (PATCHES / 'platform-test.cpp').read_text(), flags, 'clang++')
        upstream = (PATCHES / 'upstream/peripherals-test.cpp').read_text()
        protocol = upstream[upstream.index('static void descriptor('):upstream.index('struct MMIO {')]
        protocol += upstream[upstream.index('static void touch()'):upstream.index('static void buttons()')]
        protocol = '#include <cassert>\n#include <cstdio>\n#include <cstring>\n#include <vector>\n#include <utility>\n#include "S3910.h"\n#include "Reports.h"\n' + protocol
        protocol += '\nint main() { descriptor(touchDescriptor,sizeof(touchDescriptor),true); touch(); touchV2(); edgeContacts(); puts("PASS: actual TouchComm v1/v2, CRC/retries/limits, touch identity/contact release"); }\n'
        protocol_flags = ['-std=c++17', '-I' + str(PATCHES / 'upstream'), str(PATCHES / 'upstream/S3910.c')]
        execute(directory, 'touchcomm', protocol, protocol_flags, 'clang++')
        geni = (PATCHES / 'upstream/geni-spi-test.c').read_text().replace('../GeniSpi.h', 'GeniSpi.h')
        execute(directory, 'geni-spi', geni, ['-std=c11', '-I' + str(PATCHES / 'upstream'), str(PATCHES / 'upstream/GeniSpi.c')])
        functions = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-display-trace.py'))['function']
        driver = (PATCHES / 'FairladyTouch.cpp').read_text()
        preflight = driver[driver.index('        unsigned count = read(0x20)'):driver.index('        UfsSmmuPlan plan =')]
        smmu = (PATCHES / 'touch-dma-test.cpp').read_text().replace('@PREFLIGHT@', preflight)
        execute(directory, 'touch-dma', smmu, ['-std=c++17', '-I' + str(PATCHES / 'upstream')], 'clang++')
        adapter = functions(driver, 'transfer', 'int ') + functions(driver, 'readTouch', 'static int ')
        adapter_source = '''#include <cassert>
#include <cstdint>
#include <cstring>
#include "GeniSpi.h"
#include "S3910.h"
static unsigned calls;
static int result;
static uint32_t fairlady_touch_sample, fairlady_touch_header;
static int geni_transfer(geni_spi *spi, const uint8_t *tx, uint8_t *rx, size_t size, int keep) {
    assert(tx && rx && !keep);
    for (size_t index=0; index<size; index++) assert(tx[index]==0xff);
    memset(rx,0xa5,size); calls++; spi->snap_irq=0x1234; return result;
}
struct FairladyTouch {
    geni_spi spi={}; bool dmaExposed=false;
#define geni_spi_transfer geni_transfer
''' + adapter + '''
#undef geni_spi_transfer
};
int main() {
    FairladyTouch device; uint8_t bytes[S3910_PAYLOAD_MAX+8]={};
    assert(!device.readTouch(&device,bytes,4) && calls==1 && fairlady_touch_header==0xa5a5a5a5);
    assert(device.readTouch(&device,bytes,sizeof(bytes))==-90 && calls==1);
    assert(device.readTouch(&device,nullptr,4)==-22 && device.readTouch(&device,bytes,0)==-22);
    device.spi.use_dma=1; result=-110;
    assert(device.readTouch(&device,bytes,4)==-110 && device.dmaExposed && fairlady_touch_sample==0x1234);
}
'''
        execute(directory, 'actual-read-adapter', adapter_source, ['-std=c++17', '-I' + str(PATCHES / 'upstream')], 'clang++')
        fixtures = DEVICE / 'drivers/BootProgress/Test'
        console = (fixtures / 'console.c').read_text().replace('#include "../BootProgress.c"',
            '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console)
        original = (fixtures / 'scanout-hud.c').read_text()
        decoder = original[original.index('static void decode('):original.index('\nint main(void)')]
        source = (DEVICE / 'patches/run106/compact-hud.c').read_text().replace('@DECODE@', decoder).replace('RUN106', 'RUN108')
        source = source.replace('strstr(text, "SW5 c/l/d/e=")', 'strstr(text, "TOUCH ready")')
        source += '\nvoid fairlady_input_start(void) {}\nvoid fairlady_touch_start(void) {}\nvoid fairlady_touch_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "TOUCH ready r=0 v=0 n=3 b=1f h=a5"); }\n'
        hud_flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
            '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
            '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
            '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
            '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_LSD_LONGRUN=1',
            '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1', '-DXNU_FAIRLADY_SWAP_PATH=1']
        execute(directory, 'compact-hud', source, hud_flags)
    report = dict(asan_ubsan=True, scoped_gpio9_avdd_and_vddi_1800mv=True,
                  wrong_owner_duplicate_identity_readback_and_timeouts_refused=True,
                  exact_l4b_e0_unique_vrm_lookup=True, rsc_v2_v3_v4_active_only=True,
                  canoe_clock_and_correct_pin_offset=True, original_touchcomm_v1_v2_exercised=True,
                  original_geni_pio_and_se_dma_exercised=True, actual_read_adapter_exercised=True,
                  smmu_geometry_conflicts_and_owned_high_dma_exercised=True, four_row_hud_and_fault_priority=True,
                  hardware_tested=False)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
