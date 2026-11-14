# Run188：IB外层线程/完成协议与首错定位

## 19:16实机通过

照片alive0x3c（60秒）：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 b=8/8 v=8/1 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`，蓝/浅蓝/棕/深蓝四块实际可见。
原BO8轮、两张surface、8轮36词IB主体/15词父流提交、8次准确设备fence验收、用户直接像素/保护区及内核回读、8次完成快照、CPU可见呈现、撤映射/解除固定/释放/Finish/关闭全部通过；Run187的首IB空闲检查失败已越过。
这证明本版联合分层方案通过，未单独隔离线程同步、完成戳位置与新增WAIT_FOR_IDLE各自的因果，不把其中一项说成已证明的唯一硬件根因。
证据`patches/run188/hardware-20261107-1916.json`；原图备份`out/current/run188/analysis/run188-20261107-1916.jpg`。当时系统`copy0/ffffffff retire0`、未显示交接，不能据此判回归，亦未验收交接后补绘、系统GPU合成、长期稳定或UFS超时修复。
Run188固定为IB提交/设备完成/可见测试基线，不再重复相同探针；后续转可复用IB/资源及多IB提交合同，再接匹配A840v2用户态。原boot/编译源码/6569文件源码归档保留，归档SHA256 `1b75c82904cbb762b05cc05c9cd9338ab4d3e0036732e22a745ff7025152eff4`早于这次观察，不覆盖原字节。

## Run187输入与不确定性

18:55实测`GPUUSR s=4/e00002bc c=1 n=8/8 i=2/0 b=0/0 v=0/0 ok=0 p=1 e=212 u=34/0 r=0 x=4/0`，alive0x30（48秒）。原BO八轮和两张surface导入通过，首IB的RAW返回成功后gpuIdle失败；没有IB完成、surface写入或可见呈现成功证明。
212未区分AO busy超时、故障采样、前/后置健康失败，照片不能证明具体死锁、取指权限或唯一硬件根因。证据`patches/run187/hardware-20261107-1855.json`；不根据这张图认定panic或900e，后续存活亦未观测。

源码核对发现Run187将含CP_THREAD_CONTROL/SYNC_THREADS及最终完成戳的45词直接RAW流整体放进IB。固定13T `8c1829588f75490093c74d42143305d292c26114`的`NativeAdrenoRing.cpp::emitPrologue/emitFramedFence/submitWords`将线程/同步及最终完成戳放在IB外层；原PM4平铺模型未覆盖这一层级差异。
Run188纠正该分层合同并补精确首错记录，**不声称该差异已经被实机证明是唯一根因**。

## 实现

- 用户规范输入仍是45词，但FGPU ABI升为6，严格匹配新内核/探针；其他wire结构大小不变，权限与签名门不扩大。
- 内存IB只放原规范流的中间36词：cache/目标配置、A2D绘制和清理；不含CP_THREAD_CONTROL、嵌套IB或最终设备时间戳。
- 外层RAW共15词：头、原已通过的同步BR选择、CP_INDIRECT_BUFFER(36词)、WAIT_FOR_IDLE、独立内核页CACHE_CLEAN完成戳、恢复BOTH线程。最终完成戳在IB返回后才执行，不能以IB内的早期写回代替返回/排空证明。
- 仍用原内核NC ring第二页暂存，无SMMU/执行权限/路由/时钟/安全窗口/GMU固件变更，15词不超过RAW32词上限。不把A830 AP ring或完整通用渲染的BOTH线程用户态策略套到本机受控BR-only 2D流。
- 保留ACK、AO busy期限、前/后置健康、设备完成、共享页/保护区/cache和暂存流验收；不放宽gpuIdle，不加重试/复位。未知完成仍保留命令、映射、persistent pin及引用，不提前清零/释放。
- 每次IB保存gpuIdle的分支与既有AO采样、实际私有完成页值；不额外读取在途GX寄存器、不滚屏、不强制重绘。

成功仍是原六行HUD。失败时GPUUSR只保留关键字段，确保80列内能看到`e`、`z`、n/i/b/p/u，而不是把新诊断追加到被截断的行尾。原panic捕获/重绘不变。

## 测试镜像

- `artifacts/current/run188/UniXNU-fairlady-run188-ib-framing-boot.img`
- 大小：90,648,576字节；SHA256：`ecf100da6c724dc09a16aeda02549a6a18e93a66f33acdb8b643303c7ad7aed1`。
- **只换boot**，根盘/unixnu分区不动；正确Run36 UEFI、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控、六行HUD与UFS30秒只读期限/失败隔离保持。
- 原Run186可见测试实测基线及Run187失败发布物/编译源码/归档保留，不重测旧失败镜像。

成功看四块蓝/浅蓝/棕/深蓝实际可见，以及`n=16/16 i=2/8 b=8/8 v=8/<正数> ok=1 u=21/0`。原BO8轮作对照、surface8轮走新IB，用户直接像素/保护区、内核交叉回读、显式设备fence、呈现、释放/关闭一并验收。

若失败，末行示例：`GPUUSR e=212 z=4/800000/0 n=8/8 i=2/0 b=0/0 p=1 u=34/0`。
`z=分支/AO值/实际设备完成戳`：

| 分支 | 含义 |
| --- | --- |
| 1 | 提交环境/activeBoot不满足 |
| 2 | 在途故障采样发现错误，原GMUC/GPUF仍优先 |
| 3 | AO采样前的健康检查失败 |
| 4 | AO未满足空闲条件，原有期限/次数结束 |
| 5 | AO已空闲，但后置GX健康检查失败 |
| 6 | 空闲和后置健康通过；若仍失败，应看e所指的后续完整性/cache阶段 |

AO为ffffffff可能尚未采样或读数无效，不能直接当作真实busy寄存器值；完成戳为零也不能单独证明IB完全未执行。只需一张完整HUD及可见区域的照片，无需密集采集。

## 本地验证与边界

`python patches/run188/build.py`已完成8对象ARM64编译、ASan/UBSan回归、重链/prelink、独立正确Run36拆包与签名/信任校验。新模型区分外层/IB深度，检查线程同步和最终fence仅位于父流，拒绝旧5词信封/完整45词IB及禁用前缀，逐词对照原A2D主体。
新增IB不返回时父流完成戳不执行、AO保持busy、资源不回收；保留缺ACK/fence/像素/cache、暂存损坏、跨session/旧fence/尾部拒绝。实际gpuIdle六分支和生产GPUUSR格式化代码均执行测试，成功/失败关键信息在80列内，截断不越界。
原导入/双TLB/非连续页/私有fence/cache、11类创建/锁失败、CPU显示交接补绘、panic和UFS回归保持；原控制台与Run187仅版本文字不同。
构建/测试/指令/源与复用输入哈希记录在`out/current/run188/analysis/`；`python patches/run188/snapshot.py`归档并逐字节回读，不覆盖旧归档。

随后19:16实机验收通过如上。仍是同步受限2D与CPU复制呈现，不是NativeAdreno ABI2、通用异步队列、零拷贝、Hello/Metal/3D或系统GPU合成，长期稳定及UFS硬件故障解决亦未验收。
