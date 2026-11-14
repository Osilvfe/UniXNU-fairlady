# Run142：GPU MMU、真实微码、上电、CP 与签名 ZAP 一次合并

## 实测起点与目标

Run141 的17:01照片确认：
```text
GMUB s=12/0 fw=100 ack=6 mem=5/80K cn=0 rst=0
```

START 已接受，实际5项RAM分配共80KiB；4263页和SID5/bank20通过。
这证明固件服务链，不证明GPU已经工作，也不能由总量反推这5项分配的类型。
证据：`patches/run141/hardware-20261104-1701.json`。原Run141镜像和发布快照不改。

本轮不再增加一轮只读探针：合并从GPU映射到第一条实际GPU内存写入的完整候选路径。
**目标是GPU执行闭环，不是声称Hello/Metal渲染已可用。**
只有真实设备写出结果，才允许报告CP验证成功；CPU不写成功哨兵，ACK不当作执行完成。

## 一次实现的链路

1. 从实际SQE/AQE跳过4字节文件头，复制到自有NC物理backing；只这些GPU微码页可执行，
   并设为privileged/read-only。AQE仅装载、不启用AQE/LPAC功能；数据页仍NX。
   首次CP初始化所需4KiB pwrup页保持零初始化空列表，符合厂商首次CP init先运行、后patch列表的顺序；
   暖启动、IFPC和preemption均不启用。
2. 所有START共享分配与新增SQE/AQE/pwrup/fence一并构建真实低32位GPU页表，
   数据VA改为自有 `0x80000000` 窗口，避开native32的 `0xf0000000–0x100000000` 安全TSB范围。
   不是KGSL split/per-process profile，也不支持硬件页表切换/用户上下文。
3. 只有GPU GX确认关闭才选择未路由且SCTLR.M清零的独占bank/ASID，按实际DTB的SID0和ACTLR0x32b配置。
   使用同一QTB500调试口逐页验证GPU数据与可执行页，恢复调试寄存器，保留SID0路由；
   原GMU的SID5、bank20、页表和backing保持。
   激活前冻结GPU图，之后拒绝新的GFX分配；不在GPU可能运行时重建页表。
4. 发blocking HFI GX/BW vote：已核对的222MHz/index1、BW1、AB不更新。
   然后按厂商GPU OOB bit30请求、bit31确认并清确认位；没有ACK或未真正上电则拒绝访问GX寄存器。
   这是GMU带宽请求，不冒充独立AP ICC投票或实测频率。
5. 从匹配Gen8.2.1厂商表生成191项寄存器写入：UBWC6/MAL32/HBB16、GMEM64MiB基址、
   bicubic、noncontext、保护区间、BR/BV/DDE权限、CP错误掩码、native32安全窗口。
   HWSCHED RBBM错误mask为0x13400042；GPU中断归GMU，AP GIC不盲启。
   正常路径先配置、再SQE基址、再真实HFI RAW CP_ME_INIT，不套A740的GPU启动。
6. CP init和真实idle通过后，才按厂商顺序认证ZAP。严格解析实际ELF32/MDT；
   独立4KiB对齐、物理连续NC metadata拼接ELF头和hash；
   PAS13查询→INIT_IMAGE→MEM_SETUP→复制payload→AUTH_AND_RESET。
   只写实际DTB预留 `gpu_microcode_region@9959a000` 的前4KiB，整个预留为8KiB，
   不使用分区，也不拿普通RAM伪装安全认证。32次有界x6中断恢复；任一否定结果都拒绝。
7. 只有实际认证成功后才发CP_SET_SECURE_MODE(0)，无直接TRUST_CNTL降级；
   恢复GMEM保护后，RAW CP_MEM_WRITE只能写自有fence页上的固定 `0x47505538`。
   继续等真实内存结果及idle、检查CP/FW/AO/SMMU，全部通过才报告成功。
8. 保留10ms后台健康服务。成功暂持GPU OOB，避免无关熄电路径；没有正常低功耗/重启/恢复。
   失败先捕获再复位CM3，所有新旧GPU backing、映射和ZAP metadata均隔离保留。
   **CM3复位不证明GPU已经停机**，不能释放资源、重用地址、自动重试或据此宣称已安全关GPU。

新增源码审查：`gpu-exec-source.json`、`gpu-exec-audit.py`、`gpu-register-profile.py`。
厂商graphics固定revision `d447f713d6403f707a2910383495f4ada98cfa4d`；
MDT/SCM固定platform revision `fc30e54174d254ff7f33622a9278e4435f6718d2`。
本次重新fetch用户指定NativeAdreno-myron/a8xx，仍为5bbeb3b；
一加13T最新文档的GPU仍是host-verified，不能作为15T实机渲染已解决的证明。

## 镜像与屏幕

```text
artifacts/current/run142/UniXNU-fairlady-run142-gpu-exec-boot.img
90,521,600 bytes
SHA256 b5f126f4cd699834563a1987bffc139a760cdd8245f382fc4013fe1d1320ce89
```

只换boot，沿用Run92的21H461根盘、正确Run36 shim/UEFI/DTB、4GiB RAM/1GiB RAM Data、
cpus=1、208项var、物理盘写入OFF。CPU显示/Hello/触控/panic路径不变。

仍六行HUD，末行以GPUX取代旧GMUB，不增加行数：
```text
GPU A840 gpu-cp-write fw=4/4
GPUX s=30/0 cb=<bank> hw=<已测>/<总数> cp=1 zap=1 fence=47505538
```

bank和GPU页数来自实际分配，不预设。**s30/0、cp1、zap1、fence47505538四项同时满足才是执行通过**。
它不是绘制帧，也不会让Hello自动变成GPU合成；不把CP写内存偷换成3D/Metal渲染。

失败拍完整六行即可，不必等很久或密集录像：

| s | 含义 | 特别注意 |
| --- | --- | --- |
| 20 | 微码/backing/资源前置 | result100 |
| 21 | SID0 GPU MMU/ECATS | m阶段/细分错误、cb、hw、va、par |
| 22 | 222MHz/BW1真实vote | h为实际HFI错误/data/status |
| 23 | OOB或GX实际上电 | 请求/确认超时100ms，有界退出 |
| 24/25 | 寄存器配置/SQE基址 | cp、at、v |
| 26 | CP init/idle | 真实HFI与CP/SMMU错误 |
| 27 | PAS签名认证 | z阶段/错误、smc传输结果/固件返回 |
| 28/29 | 安全切换/实际写入 | 不用CPU填结果；缺哨兵200ms失败 |
| 31 | 后台硬件健康 | 捕获后隔离，不重试 |

## 本地验证与未完成部分

- 原六命令START与全部256个队列起点、ACK/F2H/error/超时隔离回归。
- GPU完整10阶段失败矩阵、OOB及结果超时、仅自有RAW包、8320种PM4 parity与固定参考helper逐项比对。
- 真实ZAP ELF、所有截断前缀、metadata拼接、8条PAS调用ABI、x6恢复、所有SMC失败和前后guard页。
- SID0新bank19模型、GPU可执行/只读PTE、真实表walk，既有SID5/bank20寄存器逐字节不变；
  4263页GMU/138指令页旧验证保留，新增实际GPU叶页ECATS。
- NC生产汇编、旧触控/UFS/panic/PLL回归，完整源码relink/prelink、early alignment、
  Run36拼接、同版root/配置/信任不变，旧镜像/快照、catalog和新源码快照回读。

上述是本地模型/二进制检查，不替代真实GPU、GMU、TrustZone实测。
GPU通用提交/动态VM/fence服务、native17 IOUserClient、匹配A840的Turnip/Metal用户态与IOSurface呈现尚未接入；
因此**Run142不宣称GPU渲染可用或Hello加速**，也不发布假加速服务。
这些接口必须在真实CP执行通过后继续集成；上游Metal/Turnip构建成功也不能替代本机端到端实测。
无真实SEP、RAM Data重启丢失和运行资格false保持；未操作手机。

发布前两稿在 `out/build-attempts/run142-initial/` 和 `out/build-attempts/run142-health-review/`，
最终镜像/构建报告在out/current/run142，最后一次审查修复后台GMU失败时GPU状态未更新的问题；
不覆盖任何旧发布产物，临时文件不写/tmp。

```sh
python3 patches/run142/build.py
TMPDIR="$PWD/out" python3 patches/run142/test.py
TMPDIR="$PWD/out" python3 patches/run142/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run142/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run142/build/fairlady/kernel/kernel.macho --report out/current/run142/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run142/prelink/kernel.prelinked.macho --report out/current/run142/analysis/early-prelink-alignment.json
TMPDIR="$PWD/out" python3 patches/run142/verify.py
python3 patches/run142/snapshot.py
```

## 发布后实测：2026-11-04 18:35

照片确认 `GPUX s=23/104 h=0/0/0 cp=0 fs=400 va=1fcc9c8f027cd rst=1`。
已越过GPU MMU与vote，未进入CP初始化；旧HUD不含OOB/GX，无法判断是否收到OOB ACK。
后续核对发现GPUCC+905c实际为GX BCR，Run142误用bit31作为上电判据；
另有GPU适配器word4000–dbff写入被静默丢弃的问题。两项软件缺陷在Run143一并修复，
不根据本照片声称OOB或GPU执行通过。fs400仅FORMAT，不是翻译/权限故障，FAR无效。
证据：`patches/run142/hardware-20261104-1835.json`；原镜像和发布快照均保持。
