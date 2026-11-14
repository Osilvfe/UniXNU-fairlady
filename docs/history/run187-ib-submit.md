# Run187：真实IB取指、受控用户PM4与显式设备栅栏验收

## 18:55实机失败

照片alive0x30（48秒）：`GPUUSR s=4/e00002bc c=1 n=8/8 i=2/0 b=0/0 v=0/0 ok=0 p=1 e=212 u=34/0 r=0 x=4/0`。
原私有BO八轮通过、两张surface导入完成，但首个IB请求在RAW返回成功之后的gpuIdle检查失败；没有surface完成、呈现或fence实测成功。212可能是AO busy超时、健康检查或故障采样失败，旧版未保留这些分支，不能仅凭图片断定具体死锁、SMMU权限或取指故障。
源码核对发现本版把含前后CP_THREAD_CONTROL/SYNC_THREADS及完成戳的整个直接RAW流放入IB；固定13T的NativeAdrenoRing将提交线程/同步和最终完成戳放在IB外层。这是应纠正的提交分层差异，尚不是已被实机证明的唯一根因。原主机PM4模型将IB平铺解析，遗漏了层级合同。
证据`patches/run187/hardware-20261107-1855.json`。原发布boot/编译源码/6291文件归档保留，归档SHA256 `ef0c3ab375d3cc2b98b581fe04084b2e5df660471d4457b3d510bf4143d1038d`；本次观察晚于原归档。下文是发布时实现与本地测试，不代表IB已经硬件通过。

## 基线与本轮范围

Run186于18:03实测四块可见，`n16/16 i2/8 v8/1 ok1 u21/0`，GPU→真实IOSurface→内核完成快照→CPU复制显示已通过。原boot、冻结源码和归档保留，不重新制作相同路径的色块探针。

本轮在一次镜像中推进三项：用户提交有界规范PM4及重定位合同、CP真正从内存读取45词IB、显式当前对象设备fence验收。原8轮私有BO继续走已通过的直接RAW作为对照，8轮surface改走IB，随后仍做用户直接像素/保护区检查、内核回读、四块可见呈现及资源释放。

这是**同步、串行、受限2D提交**，不是NativeAdreno ABI2/Turnip完整适配，不是通用异步队列、零拷贝、shader/3D或Hello/Metal系统GPU合成。IB本轮仅本地模型/真实源码编译验收，尚待硬件；不能把Run186的实测套到新提交路径。

## 测试镜像与观察点

- 镜像：`artifacts/current/run187/UniXNU-fairlady-run187-ib-submit-boot.img`。
- 大小：90,644,480字节；SHA256：`c13cb8c4c8cfc4da7880d58eea948b2f9cd90fa3b5d711f4b13478428773416c`。
- **只换boot**，不重刷根盘、不改unixnu分区或用户态；保留正确Run36 UEFI、4GiB/1GiB RAM Data、init208、CPU显示/触控、六行HUD、物理写入OFF及原panic捕获/重绘。
- 成功末行：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 b=8/8 v=8/<正数> ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
- `b`是8次IB提交成功/8次当前对象设备栅栏验收，`v`仍为GPU完成像素快照/CPU呈现次数。画面仍为约六成高度的蓝、浅蓝、棕、深蓝四块；视觉相同但8轮surface命令已不再走旧30/17词RAW拆包路径。
- 只需一张含四块和完整HUD的全屏照片。失败重点看`b`、`u=34/状态`（提交）、`u=35/状态`（栅栏）、`e`（GPU细分错误）；保留GMUC/GPUF首错，不必密集拍照。
- `copy0/ffffffff`仍表示尚无系统显示复制结果；可见测试不依赖先等Hello。交接后补绘与系统合成器GPU加速仍需分别验收。

## 提交合同与安全边界

`GpuIndirectWire.h`定义45词规范A840v2 A2D流，与原已通过的`gpuBuildBlitCommand`逐词对照；用户地址只用固定目标/fence重定位token和固定stamp占位符，不传任意GPU VA、物理地址或私有完成页。
`GpuUserWire.h`升级FGPU ABI5，新增selector8的280字节`FgpuSubmit`及selector9的16字节`FgpuWait`，其他记录大小不变。用户必须提供自己的有效导入句柄、准确ABI/词数、该对象上次fence、全部45词及为零的19词尾部；内核逐词验证后构造仅地址/stamp重定位的私有流，拒绝任意寄存器/嵌套IB/额外包/目标/缓存或安全状态变更。

`GpuIndirectSeq.h`把完整45词放入**原内核NC ring第二页**，由5词RAW信封发送`CP_INDIRECT_BUFFER(0x3f)`、64位IB地址和45词长度。只使用已映射、此前为零保护页的空间，不新增SMMU路由、页表权限、AP ring所有权、时钟或安全窗口；没有违反原固件RAW最多32词的限制。
IB opcode/3词payload合同参考固定13T `8c1829588f75490093c74d42143305d292c26114`的`Adreno830/NativeAdrenoSubmit.cpp`，不搬用其A830 AP ring、电源或GMU路线。

所有权按原全局提交门与session锁串行，CPU先在NC别名写入命令并执行屏障；只允许当前活跃IB及其精确地址/长度进入RAW。ACK、GPU idle、独立设备CACHE_CLEAN fence、surface cache/像素/保护区、完整IB及周围保护区全部通过后才清零暂存页、退休引用。GPU写的是既有导入页面，完成戳仍在独立内核页，不借用户surface存fence。

缺ACK/idle/fence、像素或命令被破坏、cache/健康异常均保留首错并隔离：**不清暂存IB，不取消/复位/重试，不解除仍可能被DMA引用的映射或persistent pin**。未知完成不能当作失败后可以释放。

`FGPU_WAIT`针对本次同步提交返回的、当前对象准确设备fence，重新核验实际完成页和surface完整性；不是对未来fence的异步等待，不能直接冒充上游WaitFence。重复验收幂等，不重复计数；过期/未来/跨session句柄拒绝。当前提交未验收前拒绝READ、PRESENT、FREE或再次提交。

## 本地验证与继承项

- `python patches/run187/build.py`完成8对象ARM64编译、实际源码ASan/UBSan回归、内核重链/prelink、独立Run36 UEFI/DTB/shim/header/signature/FAT校验。
- 实际C用户程序、IOKit模型、生产UserPort/VM/RAW/PM4/导入/cache路径完成8次45词IB取指、8次设备fence验收、16轮绘制/回读、2张真实布局surface、8次共享页/保护区检查、呈现和释放；主机不执行苹果原框架，不能代替实机结果。
- 每一用户命令词/尾部的篡改、ABI/长度/旧fence、跨session、RAW信封各字段错误均在DMA前拒绝；重复wait不重复退休，wait前读/呈现/释放/重用拒绝。
- 新增丢IB取指、暂存流被破坏的隔离回归，并把原像素/fence/ACK/cache/保护区错误同时覆盖直接和IB路径；未知完成时保持pin/映射/引用及暂存命令。
- 原Mach100精确锁/解锁策略、11类创建/访问失败、双context/非连续页/TLB/cache、CPU显示交接补绘、panic优先和UFS延迟/超时隔离回归保留。
- GmuMemory、GmuBoot、GpuUser、GpuStart、GpuProbeLaunch、GpuTaskImport、GpuPresent及BootProgress重编；其他链接输入逐字节复用Run186。新探针重新签名并替换仅其信任项，原苹果签名/策略不放宽。
- 原panic渲染与Run186仅版本标签不同；UFS仍继承30秒只读期限，不据本地回归宣称硬件超时根因消失。
- `out/current/run187/analysis/`保存编译/测试/拆包与`instruction-audit.json`，`python patches/run187/snapshot.py`生成不覆盖旧版的源码快照并逐字节回读。

下一步仍需IB资源/多缓冲/队列及通用资源尺寸、真正异步完成合同、匹配A840v2的Turnip与Metal桥接；本版不注册空壳系统加速器误导合成器选路。
