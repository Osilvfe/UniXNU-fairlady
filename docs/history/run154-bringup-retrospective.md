# Run154 后复盘：停止低信息量 GPU 迭代

2026-11-05。应用户要求暂停新 boot，复核 Run150–154、13T 成功旧链及匹配 SM8850 厂商源码。
本次只更新文档，不改运行源码、不构建 Run155、不操作手机、不重新采集 900e dump。
已发布镜像、源码归档及其校验值保持不变。

## 最新照片与证据边界

- 原图：`/home/osilvfe/Downloads/2026-11-05-13-35-53-312.jpg`。
- SHA256：`2fd9c15467f1c05e7735b4734fc3829e4fb575f33e8cdf2db51ac83e9f848624`。
- 可读到 RUN154 / 21H461、alive=4、RAM4096/4096M、GPU A840 power fw4/4，
  最后为 `GPUX live s=26 W=3d02054 v=1`。
- 未见 NOTIFY、CP timestamp、签名 ZAP 完成或 GPU 渲染证据。
- 本次用户说“看来又是一个瓶颈”，未明确确认 Run154 进入 900e；不能沿用 Run153 的确认。
  单张照片也不能区分冻屏、后续崩溃与仍在运行而未重绘。

`W` 是访问前软件检查点，不是出错寄存器报告或故障 PC。
`patches/run154/GmuBoot.cpp` 的 `apDoorbell` 顺序为：
写前检查点 → pending → SQE enable/store+barrier → WPTR store+barrier → NOTIFY 检查点。
检查点还经过 `GpuStart.cpp` 的字符串发布及 BootProgress 重绘；重绘存在 busy/scanout/panic 门控。
因此，照片既不能证明 SQE store 已完成，也不能证明 WPTR store 未完成，更不能定位首条 GPU 指令。

## Run150–154 到底推进了什么

| 版本 | 实际改变 | 最新可观察结果 | 可以得出的结论 |
| --- | --- | --- | --- |
| Run150 | 从 HWSCHED RAW 切换四 ACK 的 AP ring 候选 | s25/W=3d02054，用户报告 900e | AP 首次 CP 执行未证明 |
| Run151 | GBIF halt、空闲 CB0、64 槽保护表、ring 指针和寄存器核验 | 同一 s25/W，用户确认 900e | 补齐若干合同差异，但未证明故障因果 |
| Run152 | CP 包先发布、SQE/WPTR 连续写、首次 fence 前不读 GX、IRQ/GMEM 顺序 | s26/W，用户报告崩溃，未明确 900e | s25→s26 主要是软件检查点迁移，不是新硬件里程碑 |
| Run153 | GPU IAS 一致性、HUPCF/CFCFG 对齐参考 | 同一 s26/W，用户确认 900e | 未获得首次 CP 完成或更精确故障证据 |
| Run154 | 六个私有启动缓冲区改用参考低 IOVA | 本次仍是同一 s26/W | 地址布局隔离尚未产生新的可见结果 |

这些源码修改不全是无效工作，但不能把“发现参考差异”“主机测试通过”写成“900e 根因已解决”。
以前已实测的时钟、CM3、SID5/ECATS、HFI/START 是各阶段里程碑，不能自动替代新 AP 路线验收。
现有证据仍停在首次 CP 执行之前：没有可核验的 device-written timestamp/sentinel，尚未进入系统 GPU 呈现。

## 优先级一：漏了 AP 总线投票及带宽归属的等价验证

这是本次找到的具体平台合同遗漏，不是已经定位的崩溃根因。

1. 13T 成功旧链 `UniXNU-Pagani_SM8750` 的设备 revision
   `d414fffd5b04eccae3610cbd7bedc760e45fcc45`，`package/PaganiGpu.cpp` 的 `start()`，
   在 SMMU/GMU 启动前明确通过 AP RSC 投 CNOC 和三条 DDR BCM；
   为缺少共享带宽管理者的继承显示保留 HLOS 总线票。
2. 匹配厂商 revision `d447f713d6403f707a2910383495f4ada98cfa4d`，
   本地固定副本 `patches/run154/reference/adreno_gen8_hwsched.c`，
   `gen8_hwsched_gmu_first_boot()` 在 `gen8_gmu_device_start()` 前做默认档 `bus_min` 的 AP ICC DDR 投票，
   HFI 启动后查询 `HFI_VALUE_GMU_AB_VOTE` 决定 GMU AB 能力，再撤下临时启动票。
3. 本地 `GmuRailsSeq.h` 只通过 AP RSC 投 CX/MX ARC 电源票。
   `GmuHfiTables.h` 构造 CN0/SH0/MC0/ACV 的 BW 表，但上传表、收到 ACK，
   不等于已经完成 AP/HLOS 总线投票与归属交接。
   `build.py` 明确记录 `gpu_ap_ddr_bandwidth_floor_voted=False`，
   `gpu-exec-audit.py` 明确记录 `ap_icc_vote_enabled=False`；这个缺口此前已被记录，却没有成为启动门槛。

不能据此断言 GMU 没有投任何 DDR 带宽：本地仍发送 BW 表和 BW1 请求。
缺的是 AP 启动底票、AB/IB 归属、共享显示需求及最终有效状态的等价证明。
这比继续无观测地试改 IOVA 或容错位更应优先核对。
不能直接复制 13T 的最高带宽数值：应使用本板 cmd-db/DT、单位、VCD/commit/wait、实际 ACK 和共享 RSC 所有权。

### 排除一个容易误判的字段

本地 DCVS payload 的 `bw=0xffff0001` 不能直接当成非法 CNOC 索引。
同版 `reference/adreno.c` 的 `adreno_gmu_bus_ab_quantize()` 明确规定：
未启用 GMU AB，或 AB 为 `INVALID_AB_VALUE` 时，高 16 位返回 `0xffff`；
`adreno_gen8_gmu.c` 把该值与低位 `bus_level` 合并。
这与本地禁用 GMU AB 的编码相容，但不证明 AP 平均带宽已有人负责。
不得为追求与 13T 字面一致而把它盲改为 1。

## 优先级二：AP 路线仍是跨代假设

13T 成功链是 A830/SM8750/gen80000；本板是 A840v2/SM8850/gen80200。
AP ring/PM4 可复用不等于板级权限、GMU 固件模式和完整启动合同自动相同。
四条 HFI 命令被接受，也不足以证明 A840v2 固件支持目前这套 AP CP 接管。
反过来，原厂走 HWSCHED 并不能单独证明 AP 模式不可能；旧 A830 厂商也有 HWSCHED 路径。

原生 HWSCHED/AQE 路线另有已确认缺口：Run148 收到 kind5/flags1007 的真实 secure 分配请求，
本地没有完成 protected page ownership 和 secure domain，正确受控拒绝。
切换 AP 只是在评估替代路线，不是该安全后端已完成，也不能认定补安全内存必然修复当前 AP 故障。
签名 PAS13/ZAP 与受保护内存归属不是同一件事；不提前搬 ZAP、不以 TRUST_CNTL 或普通 RAM 假造后端。

## 方法上需要纠正的地方

- 末屏是最后一次成功绘制，不是最后一次执行。没有 NOTIFY 不能证明故障必在 SQE store。
- HUPCF 是故障后的事务策略；它不能预防或解释第一次故障。
- 旧高 VA 曾通过 ECATS。新低 VA 是布局隔离，不能反向宣称旧地址已经证实非法。
- ASan/UBSan 与主机测试可证明软件边界、PTE 和包布局；`gpu-ap-test.cpp` 的模型自行写入完成页，
  不能证明真实 SQE 取指、NoC/XPU 权限或 GPU 执行。应保留这些测试，但不把更多断言当硬件进展。
- 审查报告中的“不支持/未实现=false”应列作启动合同缺口，不能因它符合当前模型预期就归为可用硬件。
- 多轮同时修正多个合理差异，却没有新增可区分假设的实机观测，导致迭代有代码量、缺少信息增益。

## 下一轮门槛：先建立合同与可区分实验，再出镜像

1. 先审定 SM8850 的 AP CNOC/DDR 启动底票、AB/IB 所有者、HFI 交接及继承显示消费者；
   获得真实完成状态，失败则在 SQE 前受控停止，不继续执行。
2. 固定电源、页表、固件和安全条件，把下一项变化限制在已审定的总线合同，
   不同时再改地址、context 或 CP 包。先分清“底票失败”与“底票通过但首执行仍失败”。
3. 独立审查 SQE/WPTR 的观测方案：临界区不插入 framebuffer 重绘或危险 GX 回读；
   仅驻 RAM 的阶段标记不能在不可恢复 900e 后凭空读回，不能承诺它能替代崩溃 PC。
   若没有已确认可用的安全错误通道，继续明确保留“取指/首 PM4/NoC 权限未区分”，不再从旧末屏猜指令。
4. 平台底票等前置闭环后，若 AP 仍无首次 fence，必须重新决策是否继续证明 A840v2 AP 合同，
   或回到原生 HWSCHED 并实现真实 protected-memory 后端；不是无限复制 A830 寄存器差异。

首次 GPU 执行验收仍需 CP 完成、签名 ZAP、安全切换及独立 GPU 写回；
之后才是真实提交/VM/fence 生命周期、A840 用户态驱动及 IOSurface 呈现。
既有 CPU Hello、HFI ACK、MEM_WRITE 哨兵都不能等同于 GPU 渲染可用。
正确 Run36 UEFI/shim/DTB、21H461 根盘、4GiB/1GiB RAM Data、cpus=1、init208、物理写入 OFF、
CPU 显示/触控/panic 和六行 HUD 继续保持；本次无需用户重测旧版。
