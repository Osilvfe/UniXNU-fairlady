# Run155：补 AP CNOC/DDR 启动底票

## 最新实测

14:46照片为 `GPUX live s=26 W=3d02054 v=1 B=2`、alive4；用户随后明确确认进入900e。
两组AP CNOC/DDR请求及清理已完成，但未见NOTIFY、CP/ZAP完成或GPU帧。
补底票没有消除故障，不能当作GPU执行推进；TCS完成也不等于有效带宽测量。
证据见 `patches/run155/hardware-20261105-1446.json`。不重复启动或采集密文dump。
下一轮仅隔离空ring SQE启用与首包提交，旧镜像/源码归档不改；下文保留发布时说明。

2026-11-05。按 Run154 后复盘，先处理已确认的板级合同遗漏，而不同时调整页表、固件或 CP 包。
这是一项单变量启动候选，不宣称已定位或修复 900e；尚未实机验证，不操作手机。

## 依据与策略

- 13T 已成功旧链 d414fff 的 `package/PaganiGpu.cpp` 在 SMMU/GMU 前投 AP CNOC/DDR，
  并在继承显示没有公共带宽管理者时保留高 IB 票。本地此前未做等价验证。
- 本板匹配厂商 d447f713 的 `adreno_gen8_hwsched.c` 在启动 GMU 前投 AP ICC DDR 底票，
  完成启动/能力协商后才交接。它的动态所有权机制不能直接等同于本地单档 AP 路线。
- 当前补的是 AP 启动峰值底票：CNOC 档1、DDR 档11，均来自已核对本板 DT 的既有表，
  不是13T常数。DDR IB=20,832,031 KB/s，CNOC IB=100 KB/s；平均带宽 AB=0。
- 由于尚无公共带宽管理者，在启动及失败后保留该保守 IB 票，不在 HFI START 后撤票，
  不由 GMU BW1 请求接管 AP 票。GMU AB 仍关闭，`0xffff0001` 编码不变。
  这不是动态 AB/IB 聚合、完整 DVFS 或最低功耗策略，可能增加功耗。

## 源码与失败隔离

新增 `patches/run155/GmuBusSeq.h`；实际硬件适配器复用 `GmuRails.cpp` 的窗口和 RSC 锁。
运行时从 cmd-db 获取 CN0/SH0/MC0/ACV 地址、单位、宽度和 VCD，
复用未改变的 `GmuHfiTables.h` 生成本板 BCM 数据及 commit/wait 边界，不硬编码资源地址。
CNOC一条和DDR三条分两组发送；共享 DRV2 与触控，检查其他 active TCS 是否有同 BCM 请求在途。

只使用本板 DRV2 的三个 active 槽中全空闲者，不碰 sleep/wake/control 槽。
GIC SPI37 必须已禁用；只读检查 GIC，不安装假处理器或更改 GIC/CPU IRQ 状态。
每组须有全部命令 ISSUED|COMPL、ready 和 fresh completion，并完成 TCS 控制/通知清理。
成功只清请求槽，不发送零带宽撤票；超时则屏蔽自有通知门、保留未知在途请求，不重试、不撤票。
共享锁覆盖两组及清理。失败后不进入 GMU/SQE，保留现有 CPU 启动路径。

调用顺序：原电源/ARC/时钟 → secure CX → 新 AP 总线票 → 原固件装载/内存/HFI → 原 GPU 执行。
两组完成前后 CM3 均须 reset=1；没有把票放到首 SQE/WPTR 临界区。

与 Run154 相比，既有运行 `.h/.cpp` 只改 `GmuRails.h`、`GmuRails.cpp`、`GpuStart.cpp`，
其余 GPU/触控源码逐文件字节相同；新增一份总线序列头。
HFI表、四ACK/BW1、IOVA/PTE、CB0/SID0/SID5、TSB、固件、签名PAS13/ZAP、IRQ/GMEM顺序均不改。
末行只追加 `B=` 或失败时替换为 `GPUB`，不加HUD行、不加滚屏，也不改变SQE/WPTR观测时序。

## 本地验证及边界

- ASan/UBSan 执行实际生产总线序列：RSC v2/v3/v4、两组ACK、VCD wait、正确数据、保留票、
  空闲槽选择、同资源在途冲突、共享外部槽保留、GIC已启用拒绝、复位/元数据/读回失败、
  无fresh通知、部分ACK、延迟ready、超时及清理失败。报告保留源码哈希收据。
- 完整主机回归和源码编译/预链接通过；发布还检查正确 Run36 UEFI/FAT/根盘/ADT/容量、
  原有资格标记、early-alignment、参考/安全审查、catalog及源码归档，详见本轮 analysis 报告。
- 主机模型不能证明硬件有效带宽、真实 GPU 取指或 NoC/XPU 权限；
  `B=2` 只证明两组请求完成和清理，不是带宽实测或 CP 完成。
- 原生 HWSCHED 的 protected-memory 后端仍未实现，A840v2 AP 路线仍未获首次 fence 验收。

## 产物与测试

`artifacts/current/run155/UniXNU-fairlady-run155-ap-bus-boot.img`

90,533,888字节；SHA256：
`ff40802c716f019dffa029a75311652fac1a6f792c0c2e6936197cf373e876c0`。

只换 boot；保持正确 Run36 UEFI/shim/DTB、同一21H461根盘、4GiB/1GiB RAM Data、
cpus=1、init208、物理写入OFF及CPU显示/触控/panic。旧镜像与源码归档不覆盖。

| 观察 | 意义与所需反馈 |
| --- | --- |
| `GPUB s=.../... B=...` | 底票未闭环，尚未进入本轮 GMU/SQE；拍完整末行即可 |
| `GPUX live ... B=2` | CNOC/DDR两组票及清理已通过；保留阶段/W/NOTIFY和是否900e |
| 同一 `s26 W=3d02054 ... B=2` | 仍无首次 CP 完成证据；不能继续把末屏当故障PC |
| `GPUX s=30/0 ... cp=1 zap=1 fence=47505538` | 首次执行闭环候选，尚不是系统GPU渲染验收 |

无需重测旧版、长时间等同一末屏或再次采集密文dump；如失败，最后完整六行及运行/900e现象足够。
本轮源码归档和验证报告位于 `out/current/run155/analysis/`。
