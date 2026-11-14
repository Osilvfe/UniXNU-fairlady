from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/run90-analysis'
UFS = DEVICE / 'out/linux-controller/drivers/NativeUfs'
SOURCE = DEVICE / 'out/run90-build/fairlady/ufs-source'


def run(name, source, includes=()):
    fixture = ANALYSIS / (name + '.cpp')
    fixture.write_text(source)
    binary = ANALYSIS / ('test-' + name)
    with (ANALYSIS / (name + '.log')).open('wb') as stream:
        subprocess.run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-function', '-g', '-fsanitize=address,undefined',
                        *['-I' + str(path) for path in includes], str(fixture), '-o', str(binary)],
                       stdout=stream, stderr=subprocess.STDOUT, check=True)
        subprocess.run([str(binary)], stdout=stream, stderr=subprocess.STDOUT, check=True)
    print(name + ' passed', flush=True)


commands = (UFS / 'tests/RootCommands.cpp').read_text()
bridge = (UFS / 'tests/RootCommandsBridge.cpp').read_text().replace('"../', '"' + str(SOURCE) + '/')
commands = commands.replace('#include "RootCommandsBridge.cpp"', bridge).replace('int main()', 'int upstream_main()')
commands = commands.rstrip().removesuffix('}') + 'return 0;\n}\n'
commands = '#define XNU_FAIRLADY_PERSIST_DATA 1\n#include "StorePolicy.h"\n' + commands
commands += r'''
int main() {
 using namespace fairlady_data;
 reset();std::array<uint8_t,131072> bytes={};
 assert(!hostLogOpen(window_first,window_blocks));
 assert(!hostStoreOpen(window_first-1,window_blocks));
 assert(!hostStoreOpen(window_first,window_blocks+1));
 assert(hostWrite4k(0,window_first,1,bytes.data(),true)==kIOReturnBadArgument&&!writes);
 assert(hostStoreOpen(window_first,window_blocks));
 assert(!hostStoreOpen(window_first,window_blocks));
 assert(hostWrite4k(0,window_first,1,bytes.data(),false)==kIOReturnBadArgument&&!writes);
 assert(hostWrite4k(1,window_first,1,bytes.data(),true)==kIOReturnBadArgument&&!writes);
 assert(hostWrite4k(0,window_first-1,1,bytes.data(),true)==kIOReturnBadArgument&&!writes);
 assert(hostWrite4k(0,window_first+window_blocks,1,bytes.data(),true)==kIOReturnBadArgument&&!writes);
 assert(hostWrite4k(0,window_first+window_blocks-1,2,bytes.data(),true)==kIOReturnBadArgument&&!writes);
 assert(!hostWrite4k(0,window_first,32,bytes.data(),true));
 auto cdb=device.data()+kUcdOffset+16;
 assert(cdb[0]==0x2a&&cdb[1]==8&&cdb[7]==0&&cdb[8]==32);
 assert((uint64_t(cdb[2])<<24|uint64_t(cdb[3])<<16|uint64_t(cdb[4])<<8|cdb[5])==window_first);
 assert(!hostWrite4k(0,window_first+window_blocks-1,1,bytes.data(),true));
 assert(!hostSyncCache());assert(device[kUcdOffset+16]==0x35);
 reset(Fault::Timeout);assert(hostStoreOpen(window_first,window_blocks));
 assert(hostWrite4k(0,window_first,1,bytes.data(),true)==kIOReturnTimeout&&gHost.poisoned);
 unsigned old_writes=writes;assert(hostWrite4k(0,window_first,1,bytes.data(),true)!=0&&writes==old_writes);
 puts("PASS actual bounded WRITE10/FUA/CDB, LUN/range/size/log guards, SYNCHRONIZE CACHE, timeout quarantine");
}
'''
run('ufs-commands', commands, (DEVICE / 'drivers/PersistentData',))

native = (SOURCE / 'NativeUfs.cpp').read_text()
section = native[native.index('// ---- Persistent Data store window'):native.index('// ---- Diagnostic log window')]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#define XNU_FAIRLADY_PERSIST_DATA 1
#include "StorePolicy.h"
constexpr unsigned kDataMax=131072,kIOReturnSuccess=0;
struct {bool ready=true;} gHost;
static unsigned mode=2,reserve=1024,gpt_status=0,physical_writes=0,physical_syncs=0,physical_opens=0,physical_reads=0;
static bool host_open=false;
static int PE_parse_boot_argn(const char *key,void *target,unsigned size){assert(size==4);*static_cast<unsigned *>(target)=std::string(key)=="sheng-data-persist"?mode:reserve;return 1;}
extern "C" unsigned native_ufs_store_gpt_check(void){return gpt_status;}
static bool hostStoreOpen(uint64_t first,uint64_t blocks){assert(first==fairlady_data::window_first&&blocks==fairlady_data::window_blocks);physical_opens++;if(host_open)return false;host_open=true;return true;}
static unsigned hostRead4k(unsigned lun,uint64_t first,unsigned blocks,void *target){assert(lun==0&&first>=fairlady_data::window_first&&first+blocks<=fairlady_data::window_first+fairlady_data::window_blocks);physical_reads++;memset(target,0,blocks*4096);return 0;}
static unsigned hostWrite4k(unsigned lun,uint64_t first,unsigned blocks,const void *source,bool fua){assert(host_open&&lun==0&&source&&fua&&first>=fairlady_data::window_first&&first+blocks<=fairlady_data::window_first+fairlady_data::window_blocks);physical_writes++;return 0;}
static unsigned hostSyncCache(){assert(host_open);physical_syncs++;return 0;}
'''+section+r'''
int main(){
 using namespace fairlady_data;
 assert(kLogReserveBlocks==8192&&kExportBlocks==65536&&!gLogRegionFirst&&!gLogRegionBlocks);
 uint8_t scratch[131072]={};uint64_t first=0;const char *why=nullptr;
 assert(!native_ufs_store_open(window_blocks,&first,&why));
 gStoreGeometry={true,false,partition_first,partition_last,root_bytes,2,1,2,128};
 assert(!native_ufs_store_open(window_blocks,&first,&why)&&!physical_opens);
 gStoreGeometry.dedicatedUnixnu=true;
 assert(!native_ufs_store_open(window_blocks+1,&first,&why)&&!physical_opens);
 gStoreGeometry.imageBytes+=4096;assert(!native_ufs_store_open(window_blocks,&first,&why));gStoreGeometry.imageBytes=root_bytes;
 gpt_status=3;assert(!native_ufs_store_open(window_blocks,&first,&why));gpt_status=0;
 assert(native_ufs_store_open(window_blocks,&first,&why)&&first==window_first&&!physical_opens);
 assert(!native_ufs_store_open(window_blocks,&first,&why));
 assert(native_ufs_store_read(0,32,scratch)&&physical_reads==1&&!physical_opens);
 assert(!native_ufs_store_write(0,1,scratch)&&!native_ufs_store_sync()&&!physical_writes&&!physical_syncs);
 gpt_status=3;assert(!native_fairlady_store_enable()&&!physical_opens);gpt_status=0;
 assert(native_fairlady_store_enable()&&physical_opens==1);
 assert(!native_fairlady_store_enable());
 assert(!native_ufs_store_write(window_blocks,1,scratch));
 assert(!native_ufs_store_write(window_blocks-1,2,scratch));
 assert(!native_ufs_store_write(~0ULL,1,scratch));
 assert(!native_ufs_store_read(window_blocks-1,2,scratch));
 assert(native_ufs_store_write(0,32,scratch)&&physical_writes==1);
 assert(native_ufs_store_write(window_blocks-1,1,scratch)&&physical_writes==2);
 assert(native_ufs_store_sync()&&physical_syncs==1);
 puts("PASS actual native UFS store: dedicated pinned geometry, GPT, read-before-enable, bounded write/sync-after-enable, duplicate and overflow refusal");
}
'''
run('ufs-two-phase', fixture, (DEVICE / 'drivers/PersistentData',))
