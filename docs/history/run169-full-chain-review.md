# Run169 后全链路复盘：900e 尚未定位

2026-11-06。Run169 的 16:40 照片为 alive=4、
`GPUX live s=26 TX=83 v=1300b83 B=2`，用户已明确确认随后进入900e。
图片已重新打开，SHA256和反馈保存在`patches/run169/hardware-20261106-1640.json`。
未见GMUC/GPUF、RAW ACK、CP idle、ZAP/PAS或device-written fence。
TX是提交前绘制点；本版健康路径故意延后通知后的绘屏，不能据最后一屏定位故障指令。

**结论：异步故障监测没有捕获到可见首错，900e仍未解决；没有证据发布新的生产修复。**
本轮不构建Run170、不改CP/SQE/频率/安全常数，不要求重复启动失败版本。
原Run169 boot、153项构建源码哈希及原源码归档均重开验证，未覆盖发布物。

## 全链核对

以下区分源码合同、已通过的阶段和仍缺的硬件证据；不是“已排除所有硬件隐患”。

| 环节 | 本轮核对 | 证据边界 |
| --- | --- | --- |
| 板级/交接 | 实际DTB的窗口、IRQ、clock-names、专用GPU SMMU及SID phandle重新验收；正确Run36链和21H461保持 | 不把设备标称RAM或Android保留区当作可分配内存；没有换UEFI/根盘 |
| 电源/总线 | CX/MX ARC、GMU475/HUB150、secure CX和AP CNOC/DDR底票在释放CM3前；B=2是两组TCS完成 | 不是实时GX频率、NoC带宽或XPU许可测量；不存在“完全没有AP底票”的源码遗漏 |
| PERF/BW | 222MHz/0x34在本板四组speedbin均合法；请求222MHz不等于原厂当前191MHz | 无据可改频；也不能据请求被接受断言GX实际频率 |
| GMU/协议 | 冷固件、真实slice/VRB、HWSCHED/KPROF/CORE/AQE/START；Run163已实测七ACK和保护CSW回复 | START成功不证明后续RAW/CP执行；本轮不混用A830 AP接管 |
| 普通GPU内存 | 独立空TTBR0、TTBR1全局高区、GPU wire49位、有效IAS39位、GMU32位；微码RO/EXEC、数据NX；SID0/5通过现有ECATS门槛 | ECATS不是实际取指或DDR读写；普通arena的`hostUncached=1`仍是请求标志，不是现场属性读数 |
| 安全内存 | 页表HLOS RW/CP_PIXEL RO、319页CSW独占CP_PIXEL RW；SID2动态空闲CB，CSW处于原TSB窗口内 | GPUS的4/4是页表页归属共享计数，不是4次硬件转换；当前SID2仅验收SCM返回/上下文回读，未做SID2 ECATS或secure DMA |
| CP aperture | 原厂四VAL参数、真实CB、GX collapsed时配置；CP selector为0，LPAC selector才为1 | 原厂该调用传NULL结果，只检查transport；不能误把x1任意值当firmware拒绝再“修复” |
| GX配置 | OOB、power/clock状态、AHB fence租约及206项配置；Gen8.2.1本来共用2.0 noncontext/protect数组；AQE管线mask与微码基址已接入 | HWCG在本板原厂是CP成功后才开启；不能为试探提前写入或盲接SID1/4/7 |
| 首RAW | 11字请求、PM4 parity、16字节队列对齐、有序doorbell；队列期限、CM3/SMMU首错和pending隔离回归通过 | Run169没有RAW ACK；通知后不画屏不等于通知失败；无故障行不证明SMMU无错 |
| SQE首取指 | 新增原固件指令实验：描述符高位及scratch低位进位确实写入CP地址寄存器，然后写SQE启用 | 仅执行合成状态中的固定指令片段，不是手机固件PC证据，更不验证SID/VMID/XPU |
| ZAP/安全切换 | 原厂CP完成后才签名PAS13、unsecure及GMEM保护；PAS元数据不主动注册SHM bridge | 现有21组ZAP模型回归不代表实机到达PAS；不能用跳签名/提前解保护解决首RAW失败 |
| 写回/呈现 | stage29自有GPU fence和stage30完成门槛保持 | 无fence、无CP成功；即使fence通过，也尚需真实提交/VM/fence及用户态呈现，不能宣称GPU渲染可用 |

## 新实验：不是另一套自洽的CP包模型

`scripts/audit-fairlady-gmu-raw-bootstrap.py`使用Unicorn执行固定、未修改的
`gen80200_gmu.bin`中的`0x8ce8..0x8d96`，在`0x8d9a`有界停止。
它观察真正Thumb指令的MMIO写入，不调用本地C++的地址编程模型生成观测值。

九组独立合成输入覆盖旧低32位、当前49位全局高区、scratch跨32位进位和六个ring index：
- ring描述符低/高字进入CP_RB_BASE；scratch的RPTR/WPTR地址低/高字和加法进位均保留。
- SQE_CNTL=1在这些寄存器写入后出现；没有AP额外重复启用SQE。
- 这缩小了“固件这段代码必然截断49位地址”的怀疑，**不排除其他路径的地址错误**。

明确的模拟边界：固件globals除所需指针/index外清零；`0x2aa8` feature query返回1，
`0xbc38` ring-control helper返回合成0x204，两者被stub，**未验证其计算、真实状态或后续控制流**。
没有执行START、RAW分发、SQE、PM4、SMMU或真实设备；所有MMIO只在仿真内存。
不能将这九组通过写成“已证明实机CP取指正确”。

新增六项测试覆盖高字/进位、地址和index非法值、固件变更拒绝、观测/期望不符及报告拒绝覆盖；
既有首取指三项测试通过。另重跑53次既有冻结二进制回归：
普通内存、实际适配器/206项写入、RAW/CM3/队列、首错发布、512组安全START、CP顺序、
21组安全后端和21组ZAP场景。**未重新编译生产驱动，也没有新增实机成功证据。**

可复现入口，输出路径必须不存在：

```sh
TMPDIR="$PWD/out" PYTHONDONTWRITEBYTECODE=1 python scripts/test-fairlady-gmu-raw-bootstrap.py
TMPDIR="$PWD/out" PYTHONDONTWRITEBYTECODE=1 python scripts/review-fairlady-run169.py --output out/current/run169-review/analysis/recheck.json
```

实际本轮报告为`out/current/run169-review/analysis/full-review-final.json`，含153项源码、旧boot/归档、
已咨询原厂/XNU文件及新审查脚本哈希；DT独立报告为同目录`dtb-profile.json`。
另有先前一次`full-review.json`，它在给审查报告增加reference/source哈希前生成，保留不覆盖。
本轮增量审查资料另存`out/current/run169-review/analysis/review-snapshot.tar.gz`，逐文件重开比对；
文件清单与归档SHA见同目录`review-files.json`、`review-snapshot.json`。
这是审查资料包，不是新的完整内核源码归档；它依赖保留的Run169发布物，未替换原1957文件归档。

## 三个尚未闭合的前置证据

1. **现场CPU可见性与物理同一性。** 本地XNU的IOBuffer/IOMemoryDescriptor源码确实传递cache请求，
   不能草率声称`kIOMapInhibitCache`无效；Run133的DC ZVA panic和后续HFI成功也不支持这一断言。
   但`hostUncached`没有读取当前每页PTE/PAR或pmap属性，也未在首RAW前重新验收精确SQE/AQE/ring/backing，
   所以“所有页当前仍无cache别名/属性重置”并未被观测。应先测，再决定是否参考myron的每页cache维护，不能盲改属性。
2. **SID2转换与实际secure DMA分开验收。** 当前真实ownership/页表共享/寄存器回读都有门控，
   不等于SID2已发生可用翻译。下一候选应先按本板原厂事务属性审定受控SID2转换验收，保持已有stream和owner，
   未通过则停在CP之前；ECATS需要写TBU/握手，不应冒称只读或无风险，更不能把它当XPU数据访问证明。
3. **真实CP数据通路。** 前两项即使通过，也不能排除首次SQE/ring/保护CSW访问的SID/VMID/XPU、
   时钟/总线瞬态或固件控制权问题。需要有辨别力的前置验收或硬件故障证据，不能将更多软件断言当作实机推进。

本轮重新查询myron/a8xx仍为`5bbeb3b8d049a637a595090319835a49e58a8b56`，
13T仍为`09dccc8a3b120516e0f5e9a374b9e1c85931b459`。
13T旧链成功的AP ring与当前SM8850 HWSCHED不是同一控制合同；它的LLCC/LPAC/ACTLR策略不能整组照搬。
也没有证据说明本地关闭的IFPC/preemption/LPAC/HWCG等可选功能必须全部开启才能首次取指。

本轮未操作手机/ADB、刷写、重启、原始手机MMIO或采集密文dump；用户不需要补测Run169。
