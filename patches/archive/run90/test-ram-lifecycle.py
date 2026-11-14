from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
source = (DEVICE / 'out/run90-build/fairlady/ram-source/NativeRamBlock.cpp').read_text()
start = source.index('  IOReturn doSynchronizeCache() override {')
sync = source[start:source.index('  IOReturn doSynchronize(', start)]
start = source.index('  if (!online) { IOLockUnlock(gate); return kIOReturnNotReady; }')
prelude = source[start:source.index('  uint64_t actual;bool noMemory=false;', start)]
harness = r'''
#include <cassert>
#include <cstdio>
#include <cstdint>
#define XNU_FAIRLADY_PERSIST_DATA 1
using IOReturn=unsigned;
constexpr IOReturn kIOReturnSuccess=0,kIOReturnNotReady=1,kIOReturnIOError=2;
constexpr unsigned kIODirectionIn=1,kIODirectionOut=2;
static unsigned locks,sync_calls;
static bool sync_success=true;
static volatile unsigned native_data_persist_state;
static volatile uint64_t native_data_persist_errors;
static void IOLockLock(void *){assert(!locks);locks++;}
static void IOLockUnlock(void *){assert(locks==1);locks--;}
static bool native_ufs_store_sync(){sync_calls++;return sync_success;}
struct Descriptor{unsigned direction;unsigned getDirection(){return direction;}};
struct Base{virtual IOReturn doSynchronizeCache()=0;};
struct Driver:Base{
 bool online=true,storeAttached=false,direct=false,directFailed=false;
 unsigned mutex=0;void *gate=&mutex;
 struct {bool active=false;} overlay;
 void persistFailed(){overlay.active=false;native_data_persist_state=5;__atomic_fetch_add(&native_data_persist_errors,1,__ATOMIC_RELAXED);}
''' + sync + r'''
 IOReturn check(Descriptor *buffer){IOLockLock(gate);
''' + prelude + r'''
 IOLockUnlock(gate);return kIOReturnSuccess;
 }
};
int main(){
 Driver driver;Descriptor read={kIODirectionIn},write={kIODirectionOut};
 assert(driver.doSynchronizeCache()==0&&!sync_calls);
 assert(driver.check(&read)==0&&driver.check(&write)==kIOReturnNotReady);
 driver.storeAttached=true;
 assert(driver.doSynchronizeCache()==kIOReturnIOError&&!sync_calls);
 assert(driver.check(&read)==kIOReturnIOError&&driver.check(&write)==kIOReturnIOError);
 driver.direct=driver.overlay.active=true;
 assert(driver.check(&read)==0&&driver.check(&write)==0);
 assert(driver.doSynchronizeCache()==0&&sync_calls==1);
 sync_success=false;
 assert(driver.doSynchronizeCache()==kIOReturnIOError&&sync_calls==2&&driver.directFailed&&!driver.overlay.active);
 assert(native_data_persist_state==5&&native_data_persist_errors==1);
 assert(driver.check(&read)==kIOReturnIOError&&driver.check(&write)==kIOReturnIOError&&!locks);
 puts("PASS actual RamBlock lifecycle: read-only discovery/no-op empty sync, pre-attach writes refused, failed attach and later sync failure block all I/O");
}
'''
fixture = ANALYSIS / 'ram-lifecycle.cpp'
fixture.write_text(harness)
binary = ANALYSIS / 'test-ram-lifecycle'
with (ANALYSIS / 'ram-lifecycle.log').open('wb') as stream:
    subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    str(fixture), '-o', str(binary)], stdout=stream, stderr=subprocess.STDOUT, check=True)
    subprocess.run([str(binary)], stdout=stream, stderr=subprocess.STDOUT, check=True)
print('ram-lifecycle passed', flush=True)
