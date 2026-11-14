# Run160 后：原厂 GPU 只读对照

最新实测[Run172](history/run172-lpac-nsh.md)到达s30/cp1/zap1/fence47505538，用户确认后续alive增长、未900e。
它引入用户新增Shad0w23333的13T参考：
其记录SID1可能是首次SQE启动依赖；按本板原厂补独立CB1，并修正原厂明确要求的S2CR NSH位。
旧myron/IssacL04远端同日无更新不等于所有13T参考均无更新；新仓库固定8c182958，不混淆来源。
未再次操作ADB；SID1与NSH联合修改有效，但不能独立归因，也不把CP写回当作系统渲染证明。

[Run170](history/run170-memory-preflight.md)按固定原厂QTB500的特权数据读/非安全总线合同验收已有SID2，
不改路由和归属；同时按本地XNU AT/PAR合同核验CPU现场属性。实测C4328/S319后仍900e，未宣称CP/XPU/渲染已通过。

后续[Run161源码阶段](gpu-secure-memory.md)确认安全页表需HLOS/CP_PIXEL双归属并纠正参考来源；
[Run162](history/run162-secure-memory.md)实机已到GPUS READY、4/4页表、319页数据、SID2/CB2，用户确认后续alive增长；不证明secure DMA或GPU渲染。
[Run163](history/run163-hfi-secure-csw.md)实机已到七ACK/aq1/sec1/rst0，照片alive0x26，保护CSW回复与完整START通过，仍无CP执行证明。
[Run164](history/run164-hwsched-cp.md)已报告CP初始化阶段900e，未见RAW ACK/CP写回；PAS元数据不主动注册SHM bridge。
[Run165](history/run165-trusted-csw.md)修复CSW地址与既有TSB窗口不匹配，但实机s26/W后仍900e；未扩大trusted范围，也未获得CP执行证明。
[Run166](history/run166-three-level.md)补齐本板DT的三级页表限制，GPU/secure采用min(UBS,39)，但实测仍900e。
[Run167](history/run167-split-global.md)按原厂HWSCHED合同迁移普通GPU全局资源至TTBR1，但实测仍900e。
[Run168](history/run168-raw-fault-watch.md)按同版kgsl_regmap合同改有序通知与SMMU采样，但实机仍900e；未见GPUF不证明页表正常。
[Run169](history/run169-async-fault.md)按同版HFI bit15补CM3异步通道、有界队列与首错立即发布；不改频点、SID、权限或fault策略，但已实测仍900e。
[全链路复盘](history/run169-full-chain-review.md)继续核对固定原厂/13T/myron，未定位根因；不再将离线通过当作真实CP/XPU通路通过。

2026-11-05。Run160照片到达OBS2 36/117、ret1、ctl0/0、wp0、B2、n582、fs400，
完成1秒AO/SMMU观察和真实GPU CB0/GMU reset快照，正常路径没有复位GMU。
只证明写2和短观察闭环，不证明HALT、CP执行或渲染；照片alive9，没有后续精确alive。
证据：`patches/run160/hardware-20261105-2029.json`。

此后用户切回原厂Android，确认已有root及su授权，代理只读采集。
没有刷写、重启、sysfs写入、debugfs挂载、原始寄存器访问或snapshot/panic触发。
不再生成只换诊断常数的新boot；Run160镜像及原614文件源码归档保持不变。

## 实测事实

采集目录：
`out/current/run160/analysis/stock-gpu-20261105T131457421911Z/`。
manifest SHA256：`da515d58774904de0ae4f5045225b57ea2ccf54e8523a2b7cd39268df9ab816a`。
所有stdout/stderr文件长度和SHA256已重开核验。
第一次非root以及早期root采集另存独立目录，不覆盖；缺权限/不存在的文件均记录失败。

- PLZ110 / OP64DDL1 / SM8850，原厂导出GPU型号Adreno840v2，CPU页4KiB。
- 驱动导出当前GPU频率191MHz；18档频表含1200至160MHz，**也包含222MHz**。
  因此不能从当前191MHz推导本地222MHz非法，也不能据此改频。
  导出值不是外部硬件频率测量。
- HWCG、IFPC、ACD、LPAC、抢占、GPU/HTW LLCC及GMU_AB均导出1。
  force_clk/bus/rail_on均0，gpufaults八项均0、pagefaults表均0。
  reset_count为1464，它是驱动累计启动/复位计数，不能直接当作故障次数。
- 实机OF：SID0=gfx3d_user，SID1=gfx3d_lpac，SID2=gfx3d_secure。
  这些是stream号，不是context-bank号；没有接管任何stream。
- debugfs KGSL目录、clk_summary和regulator_summary不可用；没有为此挂载或修改系统。
  hwsched/pwrlevels/active_pwrlevel这些文件不存在，不把缺失当作关闭。
  只列出了snapshot目录，未读dump、未触发snapshot_control/force_panic等入口。

精简可发布事实见`patches/run160/stock-reference-review.json`。
原始Android输出保留在本地out目录，不加入既有公开源码归档。

## 上游与路线判断

经127.0.0.1:7890重新联网核对：
myron/a8xx仍为5bbeb3b8d049a637a595090319835a49e58a8b56；
IssacL04/Adreno740 main仍为a9a2cbb43b89d672e2921e19721a6438b738b17f。
没有取得新的匹配A840v2启动修复。成功A830旧链仍固定c61a603，
不得把新模块改名/ABI修补当成本板已成功启动。

固定SM8850厂商gen8_2_1配置选择HWSCHED gpudev并支持AQE/LPAC/抢占，
不是已经验证的A830 AP-ring启动合同。原厂运行态也确实开启这些功能；
但功能值1本身不证明它们每一项都是最小启动的必要条件，更不证明900e根因。

下一主线核对完整厂商启动合同及资源归属，尤其：
- HWSCHED/AQE的protected CSW需要真实secure ownership/domain。
  厂商kgsl_lock_sgt将HLOS页交给VMID_CP_PIXEL；不能用普通RAM句柄伪造secure kind5，
  也不能盲接SID1或SID2绕过原有拒绝。
- 原厂GMU_AB导出1，说明“gpulist没有ADRENO_GMU_AB就等于原厂运行时关闭”的推断不成立；
  本地仍是明确关闭策略，不自动翻转AB位或同时修改多个协议字段。
- 核对冷启动/保留态、内部时钟门控、实际固件控制权和MMU上下文，
  而非仅比较常数或将一次ECATS翻译通过当作实际取指证明。

当前没有足够证据宣布唯一根因，暂不再发一个仅改HUD/控制位的“修复镜像”。

## 采集工具

`scripts/collect-fairlady-stock-gpu.py`仅执行固定只读请求：
身份非唯一属性、KGSL sysfs、目录列表、IOMMU OF属性、已存在的clock/regulator导出及过滤GPU日志。
默认不调用su；仅`--su`显式使用已授权su，不执行adb root、解锁或root安装。
每次新建独立目录，逐项保存返回码/超时、原始字节/哈希；失败或断开也保留已读内容。
completed只表示请求遍历完毕，不代表所有条目成功，更不是GPU资格。

```bash
python3 scripts/collect-fairlady-stock-gpu.py --su
TMPDIR="$PWD/out" python3 scripts/test-fairlady-stock-gpu.py
```

多设备时显式指定`--serial`；不在公开文档中写出手机序列号。
测试使用模拟ADB，覆盖显式su、断开、超时、权限失败、二进制OF属性、日志筛选、
哈希回读和拒绝覆盖，未通过测试操作真实手机。
