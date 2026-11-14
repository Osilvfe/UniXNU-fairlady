# SM8750/A830 已实测 GPU 路线核查

2026-11-04，用户提供 `IssacL04/UniXNU-Pagani_SM8750`。
本轮只读比对固定源码，修正文档，不生成新 boot、不操作手机、不改固件。
Run149 仍是实测失败版本；以下不是 A840v2 已完成执行或加速的声明。

## 先区分已成功版本与最新候选

参考设备主仓固定 `47ddb3ffc0e7b8f1d5cc2ccc4669be1cb03d4a0e`。
其 STAGE6.md 记录：Run90 滑动时约 28–40 次 GPU 呈现/秒、CPU copy 频率 0；
Run91 提交/完成为 4547/4547、bad=0、约 40 次 GPU 呈现/秒。
这比 CI 编译通过更强，之前“13T 最新 GPU 状态仍仅 host-verified”的概括应撤回。
上述是参考仓库转录的用户实测，不是本机测试，也不是面板实际刷新率或持续性能证明。

2026-11-04 的 Metal-main8 用户确认进入桌面、颜色和文字正常，但没有该轮新 GPU 计数。
同日新合入的 standalone Adreno830 来自 `Shad0w23333/UniXNU-OnePlus13T` 的
`3c514bcb805d974d79d026bfec8c80b41b8e3c53`；主仓明确把该集成列为待完整编译/实测，
不能将旧版的成功结论直接赋给新集成。
核查期间 origin/main 更新到 `5a000c9`，仅变更 macOS runner 与记录；本轮证据仍固定上述版本。

## 可核验的成功链源码

| 部分 | 固定版本/文件 |
| --- | --- |
| 设备接线 | 设备提交 `d414fffd5b04eccae3610cbd7bedc760e45fcc45`，package/PaganiGpu.cpp |
| GPU ring/CP | IssacL04/Adreno740 `c61a603f7ced699439d20611d29c335757aa7f12` |
| GMU/HFI 协议 | IssacL04/AdrenoFirmware `505d0a1ac079339ee1486f0e19cfd8bd36a282a2` |
| SM8750 平台 | IssacL04/UniXNU-sm8750-common `669bceeaadc298e085f33d393c941eaca9e2c08c` |

Metal-main8 的 interface-check 源码包只含 manifest 与七个空 patch，不能当作完整源码快照。
manifest 主仓版本是 `016e735`，STAGE6 冻结描述另记 `c6fe84d`；本轮不声称已复现整套 main8 构建。
与本轮结论直接相关的设备、GPU、Firmware、SoC 源码已单独按固定版本取得并核验。
较早 main3 的 diagnostics 包确实含源码/补丁，但不能混作 main8 输入。

## 关键差异不是 ZAP 顺序，而是命令处理权

成功旧链：

1. 安全 CX、匹配 OPP/带宽投票，建立真实 GPU/GMU 页表与 SQE/AQE backing。
2. GMU HFI 发送 PERF、BW、CORE、START；可选特性只有 ACD/IFPC，板配置将二者关闭。
   没有开启 HWSCHED feature1、KPROF16 或 AQE29。
3. 取得 OOB 后由 AP 配置真实 ring 与 RPTR shadow；写 SQE/AQE 基址及 CP_SQE_CNTL=1。
4. CP init 由 AP ring 提交，等待真实 GPU fence，不经 HFI ISSUE_CMD_RAW。
5. CP 完成后认证签名 ZAP/PAS13，再由 ring 发送 CP_SET_SECURE_MODE(0)，等待 fence 后设置 GMEM 保护。
6. 另发 CP_MEM_WRITE 并核对 GPU 写回，再发布真实提交服务，连接 Metal/Turnip 和 GPU presenter。

本地 Run149 仍明确开启 HWSCHED/KPROF，AQE-off 并不等于 AP 模式；首 CP 包仍是 HFI RAW131。
因此可从参考引入一条独立 AP-ring 路线，而非继续只改 RAW 阶段探针或放宽安全分配。
不能仅给现有 HWSCHED 序列增加 CP_SQE_CNTL=1：AP 与固件双重管理 ring/CP 会引入新的风险。

## 安全结论的边界

参考并非“关掉安全就成功”：Sm8750GpuZapLoad 仍执行 PAS13 init/mem-setup/auth，
其 `CP_INIT → ZAP → CP_SET_SECURE_MODE(0)` 顺序与我们一致。
区别是成功版未启用当前触发 secure CSW 请求的 HWSCHED/AQE 功能组合。
完整 HWSCHED/AQE 的 protected-memory ownership/secure domain 仍是独立缺口，
但不能将补齐它们称为所有 GPU 启动方式的共同前置，也不能认定它们就是 s26 崩溃根因。

SM8850 的 gen80200 固件是否接受非 HWSCHED 控制、能否完成 AP ring，仍需源码适配与实机证明。
保留现有 secure 请求拒绝、签名 ZAP、正确保留区及故障隔离，不伪造安全地址/句柄。

## 后续适配边界与验收

- 可复用：AP ring/CP 管理顺序、真实 completion、ZAP 接线模式、私有提交 ABI 与呈现归属设计。
- 必须维持本板事实：gen80200 固件、Gen8.2.1 寄存器/保护表、时钟/rail/OPP、slice/fuse 信息、
  QTB500、实际 SID/bank、`0x9959a000` ZAP 保留区及正确 Run36 UEFI。不能抄 A830 的 gen80000、
  ACTLR=0x32b/0x303、GMU bank2、525MHz 或 `0x9b09a000`。
- AP 候选必须从冷状态独占 ring/RPTR/fence backing，保持已有 SID5；任一失败不重试、不改成假成功。
  OOB/GX/AHB 检查继续适用，失败资源隔离不能因改用 ring 而移除。
- 依次验收 CP 写回、通用提交/VM 生命周期与用户态 ABI、Metal/Turnip 实际绘制、
  GPU presenter 完成回调；不能将 AP ring 成功或 CP_MEM_WRITE 当作系统加速完成。
- 13T 的 presenter 映射复用、像素格式/SYSMEM、诊断开销和完成回调也有实测经验；
  等首次执行通过后应一并对照，不能只移植冷启动而遗漏呈现链。

运行 `python3 patches/run149/pagani-reference.py` 核对固定源码顺序、HFI 特性与安全调用，
输出 `out/current/run149/analysis/pagani-reference-audit.json`。
这是源码合同核查，不是驱动硬件测试；本轮不重建/覆盖已发布 Run149 镜像或源码归档。
