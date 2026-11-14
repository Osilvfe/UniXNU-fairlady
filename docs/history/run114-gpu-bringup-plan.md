# Run114 准备：GPU 上电路径与仍缺的资料

更新：2026-10-31。只做资料核对与源码取证，未写任何 GPU/GMU 寄存器，未上传固件，
未操作手机。

## Run114 实施结果（2026-10-31）

本轮把计划推进到第 1 步，同时完成 panic 线的 UFS 首错修复：

- **固件已解决**：`gen80200_gmu.bin`、`gen80200_aqe.fw`、`gen80200_sqe.fw`、
  `gen80200_zap.mbn` 从本机 `vendor_firmware` 复制到 `out/inputs/gpu-firmware/21H461/`，
  四个 SHA256 固定，已嵌入内核；HUD `fw=` 应为 `4/4`。`gmu.bin` 按厂商块头逐块解析
  正好消费全部 114231 字节（core/power/HFI/PREALLOC/PERSIST 块齐全）。
- **GPUCC 只读探针**：`GpuProbe.cpp` 只映射 `gpucc@3d90000` 的 `0x9800` 窗口，
  在 `0x9000..0x9200` 扫描，读 `0x9080/0x9094/0x905c/0x90bc/0x90ec` 并统计非
  `0`/非 `ffffffff` 的候选。HUD 第五行 `GPUC cx= hw= gx= ahb= n=/at`。
  不写 GPUCC，不映射 `kgsl_3d0` 引擎窗口，不上传 TCM，不发 HFI。
- **判定方法**：若 `cx` 读到接近 `0x80000000` 的 GDSC power-on 位、`hw` 读回合理值，
  说明 kaanapali 偏移可用于 canoe；若全 `ffffffff` 或全 `0`，则偏移/时钟未开，需继续找
  canoe 的 GPUCC 表，不能贸然写。`n/at` 是证伪用的粗计数，不是结论。
- **panic 线**：Run113 已实机确认完整渲染。Run114 给 UFS 诊断加
  `first=<首错>/<ocs>`、`end=Completed|Fatal|Timeout`；`!gHost.ready` 返回
  `kIOReturnNotReady`；首次失败后块层/发布失败不再覆盖它。超时后下一次读不再把
  `result` 改成 `e00002c2`。未做门铃未消费时的 HCE 复位，也未做 `OCS!=0` 的只读重试。
- **镜像**：`artifacts/current/run114/UniXNU-fairlady-run114-gpucc-probe-boot.img`，
  90,484,736 字节，SHA256 `d0e2d38f4255faff5fb6adebf4cd1b011e3d70287823611e60f3418e3b3a34c6`。

下一步取决于 `GPUC` 行：有合理读值则按第 2 步只开 CX GDSC/AHB 并回读 GDSCR；
仍全无效则先补 canoe GPUCC 寄存器表。GMU 固件加载、RPMh 与 GPU SMMU 仍未实现。

## 本轮进展：拿到厂商 Gen8.2.1 上电路径

发现并固定 OnePlusOSS 的 15T 分支
`OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850`
`oneplus/sm8850_b_16.0_oneplus_15t`，其中
`vendor/qcom/opensource/graphics-kernel/` 是**完整厂商 KGSL**，含
`adreno_gen8.c`、`adreno_gen8_gmu.c`、`adreno_gen8_hfi.c`、`adreno_gen8_rpmh.c`、
`gen8_reg.h`、`kgsl_gmu_core.c`。这补上了此前只能从社区 a8xx 分支推测的部分。

选定的 9 份文件原字节保存在`NativeAdreno-fairlady/vendor-gen8/`，附
`MANIFEST.json`（URL、分支、逐文件 SHA256）；只作参考，不编进 XNU。
它们是厂商 GPL/私有内核源码，不能整体搬进本项目重新授权。

## 厂商首次启动的真实顺序

`gen8_gmu_first_boot()`（`adreno_gen8_gmu.c:1542`）明确要求：

1. `gen8_gmu_aop_send_acd_state()` — 经 AOP 邮箱下发 ACD 状态。
2. `kgsl_pwrctrl_enable_cx_gdsc()` — 打开 `gpu_cc_cx_gdsc`（GPUCC）。
3. `gmu_core_enable_clks()` — GPUCC 的 `gmu_clk`/`cxo`/`memnoc`/`ahb`/`hub`。
4. `gen8_scm_gpu_init_cx_regs()` — **经 SCM 安全监控调用**初始化 CX 寄存器
   （`GPU_ALWAYS_EN_REQ | TSENSE | BCL | CLX`）。
5. `gen8_enable_ahb_timeout_detection()`、`gen8_cx_timer_init()`。
6. `gen8_gmu_load_fw()` 把 `gmu.bin` 装进 GMU TCM；`version_info`、`itcm_shadow`、
   `register_config`、`irq_enable`。
7. 申请最小 DDR 带宽，清 GPU fault，`gen8_gmu_device_start()` → HFI 上电握手。
8. `gen8_hfi_start()` 完成 GMU/AQE 启动，再取 feature info。

`adreno_gen8_rpmh.c` 里 CX/MX 电压票通过 `GEN8_DEP_VOTE_SET(cx,mx)` 组成，
依赖 RPMh（cmd-db 资源名 + RSC 邮箱），并要有 GMU 频率/电压表。

## 仍缺的资料与能力（按阻塞程度）

| # | 缺什么 | 为什么必须 | 能不能绕过 |
| --- | --- | --- | --- |
| 1 | `gen80200_gmu.bin`、`gen80200_aqe.fw`、`gen80200_sqe.fw`、`gen80200_zap.mbn` 四个固件 | GMU 是独立 CM3 核，没有 `gmu.bin` 无法启动；AQE/SQE 是 CP 固件 | 不能。必须从本机 Android `/vendor/firmware` 只读取回 |
| 2 | SCM/TZ 通道（`kgsl_scm_gpu_init_regs`） | 厂商在开时钟后必须由安全世界初始化 CX 寄存器 | 可能可跳过：只影响 ALWAYS_ON/TSENSE/BCL/CLX，基本 3D 也许能跑；需实测确认 |
| 3 | RPMh（RSC 邮箱 + cmd-db 资源名） | CX/MX/GX 供电与 DDR 带宽票都要走 RPMh | 不能跳过；替代方案是直接写 GPUCC GDSC/分支并依赖引导器留下的电压 |
| 4 | GPUCC 时钟/GDSC 具体偏移 | 需要 `gpu_cc_cx_gdsc`、`gx_gdsc`、`ahb/gmu/hub` 分支寄存器 | 目前只能从同类（x1e80100/kaanapali）推断，**canoe 的偏移未拿到** |
| 5 | GPU 专用 SMMU 编程（stream 0/1/2/5） | GMU 与 CP 的 DMA 必须隔离在独立 SMMU | 不能跳过；`stream 5` 给 GMU |
| 6 | ZAP shader 认证 | `zap.mbn` 需安全世界加载 | 若不做 secure 路径，可能可以只跑非 secure context |

第 4 项是本轮新发现的具体缺口：DTB 只给窗口地址（`gpucc@3d90000` 大小 `0x9800`），
不给寄存器布局；canoe 的 GPUCC 驱动源码不在已取到的仓库里。

## 建议的分阶段计划

1. **只读探针（下一步，风险最低）**：映射 `kgsl_3d0_reg_memory` 与 `gpucc` 窗口，
   只读 `RBBM_IDENTIFICATION`/`RBBM_VERSION`/`HCS` 等，确认窗口可访问、GPU 复位状态，
   不做任何写。这一步能验证地址与映射，且不会把设备写坏。
2. **供电与时钟**：按第 4 项补齐 canoe GPUCC 偏移后，只打开 CX GDSC + AHB，
   读回 `GDSCR` 的 power-on 状态。
3. **GMU 固件加载**：拿到四项固件后先做封装/摘要核对，再装 TCM、读 version info。
4. **HFI 握手**：`gen8_gmu_device_start`/`gen8_hfi_start` 实测。
5. **最小 CP 提交**：有界 fence + NOP，再 copy/blit。
6. 用户态呈现。

## 本轮结论

GPU 从“只有社区 a8xx 猜测”推进到“有厂商完整上电序列可对照”。真正卡住第 1 步之后
的是**四项固件**与**canoe GPUCC 寄存器布局**；SCM 是否可绕过要用第 1、2 步的只读
探针先确认。
