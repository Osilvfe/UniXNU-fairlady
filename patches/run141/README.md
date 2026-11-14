# Run141：合并 H2F_START、受限内存服务与持续健康检查

## 实测起点

Run140 的 16:22 照片确认：

```text
GMUB s=11/0 fw=100 h=1 ack=5 ctx=19708/16/18432 sl=7 rst=0
```

PERF、BW、HWSCHED、KPROF、CORE_FW_START 五步成功，实际三 slice 与 SQE/VRB 尺寸吻合。
证据：`patches/run140/hardware-20261104-1622.json`。原 Run140 镜像和快照不覆盖。
照片不是长期健康或 GPU 渲染证明。

## 本轮实际实现

一次合并服务和握手，而不是新增一屏探针：

1. **真实、有界的 RAM 分配。** CM3 释放前增加八个各 2MiB 的 GMU 堆，
   区分 cacheable VA、共享请求的 GMU privileged/write 权限。它们均为数据 NX、SMMU normal-NC，
   CPU 端仍为 NC volatile32。GMU-only 请求遵循厂商 reserve_kernel_block 的 AP00/RW 默认值；
   GFX 共享请求遵循 GMU 权限 flags，不能再声称所有动态共享页均为 AP00。
   总计 19 regions / 4263 页，原可执行固件仍 138 页；逐页 ECATS 成功才释放 CM3。
   页表池扩至 32 页，预算 8192 leaves。CM3 运行后只分割已映射堆，不重建活跃 GMU 页表或更改 TLB。
2. **可验证的共享/GFX backing。** 分配来自实际保留 arena，按 flags 构建独立 native4K、
   normal-NC、数据 NX 的低 32 位 GPU 页表，VA 从自有 `0xf8000000` 窗口分配。
   这是未来独立 GPU context 的非活动 TTBR0 配置，不是厂商 KGSL split/per-process profile；
   **尚未装入 GPU context，也没有绑定 GPU SID**。GPU 不启动、不提交任务，因此目前可以安全重建这些非活动表。
   不能把“有物理 backing 和页表”写成“GPU MMU 已工作”。
3. **完整协议应答。** 接受 legacy/v0 十字和 v1 十一字请求，始终回复厂商十一字 descriptor；
   按 mem_kind/gmu_handle 查重，host_handle 如实回显 gmu_handle，保留原请求字节数。
   校验版本、flags、尺寸、VA/size alignment、预填地址、重复请求一致性、32 条上限和池容量。
   alignment 指数最大 21，最小 4KiB，不执行不受检查的移位。
   受支持的是普通非安全 RAM 类型；secure、MMIO、preemption 特殊记录和 hw-fence 相关请求明确拒绝，
   不拿普通 RAM 冒充寄存器、安全内存或硬件围栏。
4. **START 加服务循环。** 五步前缀后发送真实 `H2F_START(id10)`，精确关联第六个 ACK。
   内存和 counter 回复使用递增的新 host sequence，req_hdr 原样引用 F2H 请求；
   counter 未实现时按厂商约定回复 lo=hi=0，表示分配不可用，不伪装已有计数器。
   platform 仅接受当前确已配置的 475MHz/index1，无需改频；其他档位拒绝。
   START 总时限 5 秒，前缀命令仍各 1 秒；消息数量和队列工作有界。START 后和后台均确认 CM3 仍未复位。
5. **持续服务而非 ACK 后离场。** 成功后保留映射和 backing，每 10ms 检查 FW/AO/SMMU、
   服务后续请求，拒绝迟到/重复 ACK、未知消息和 fatal。host IRQ 仍屏蔽，不盲接参考库的 RBBM IRQ。
   失败先捕获，再 assert CM3 reset；不重试、不释放可能仍被访问的资源、不降 clocks/rails。
   无正常恢复、GPU 关机或暖启动路径，不能据此保证长期健康。

同版厂商源码固定在 `d447f713d6403f707a2910383495f4ada98cfa4d`，
新增核对 `adreno_hwsched.c/.h` 与 `kgsl_iommu.c`，来源与哈希见 `hwsched-source.json`。
沿用用户指定 NativeAdreno-myron/a8xx 的适用部分，不套用 A740 GMU 电源表。

## 镜像与屏幕

```text
artifacts/current/run141/UniXNU-fairlady-run141-hfi-start-boot.img
90,517,504 bytes
SHA256 e075c990b5a29f428dfa8c82ef79c497e74e4b2d127b01db39b9a538e13e2e64
```

只换 boot，沿用 Run92 的 21H461 根盘，不重刷根盘或重分区。六行 HUD 不增加：

```text
GPU A840 gmu-start-ready fw=4/4
GMUM E=3 n=19 pg=4263 cb=<bank> hw=4263/4263 sid=5 on=1
GMUB s=12/0 fw=100 ack=6 mem=<分配数>/<KiB>K cn=<不可用counter回复数> rst=0
```

`mem` 的具体数值由真实固件请求决定，不预设。成功必须同时看到 s12/0、ack6、rst0；
这只证明受限 START，不是 GPU 渲染。
失败拍完整六行即可：`s=11/...` 为 START，`s=13/...` 为后续服务/健康错误；
89 协议/重复请求，90 不支持的类型/flags，91 容量/对齐，92 GPU 非活动表构建，
93 不支持的平台改频，94 前置资源门槛。此时显示 k/fl/sz；其他错误仍显示原 d/e/at/v。
77 含真实 FW/AO/SMMU 故障快照。拒绝时 rst1 是隔离，不是自动重启。

## 本地验证与边界

- ASan/UBSan：完整六命令、legacy/v1 内存、counter 不可用、平台请求；
  全部 256 个环形起点、填充/环绕、负/短/错/重复 ACK、ACK 后 fatal。
- 八种 GMU heap 属性、实际 4263 页及 138 指令页，共 4401 次模型翻译；
  GPU 非活动表实际 walk、只读/特权/NX、alignment0–21、越界/句柄冲突/资源失败不提交。
- 后台服务超过初始 128 次请求仍工作；迟到 ACK、FW/AO 故障捕获与复位隔离；START 总超时、意外 CM3 reset 也在离线覆盖。
- 保留旧触控/UFS/panic/PLL 回归、NC 生产汇编检查、完整内核 relink/prelink、
  early alignment、正确 Run36 shim/UEFI/DTB、旧发布镜像/快照哈希、catalog、源码快照回读。

离线模型不能替代固件实机，也不模拟完整 CM3/GPU。Run141 尚未实测。
GPU MMU 激活、ZAP 认证、SQE/AQE 装载、OOB/GPU boot、主动带宽和真正渲染仍未完成，
BCL/IFPC/MINBW/preemption/LPAC/AQE 功能仍关闭，CPU 显示/Hello/触控回退不改。
4GiB RAM、1GiB RAM Data、cpus=1、208 项 initial-var、物理盘写入 OFF、无真实 SEP、运行资格 false 保持。
所有日志和测试临时文件在项目 out/；发布前一并补上 START 后和后台 CM3 reset 状态门槛；未发布首稿保留在 out/build-attempts/run141-initial，不覆盖任何已发布产物。未操作手机。

```sh
python3 patches/run141/build.py
TMPDIR="$PWD/out" python3 patches/run141/test.py
TMPDIR="$PWD/out" python3 patches/run141/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run141/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run141/build/fairlady/kernel/kernel.macho --report out/current/run141/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run141/prelink/kernel.prelinked.macho --report out/current/run141/analysis/early-prelink-alignment.json
TMPDIR="$PWD/out" python3 patches/run141/verify.py
python3 patches/run141/snapshot.py
```

完整历史：`docs/history/run141-hfi-start.md`；剩余路线：`docs/gpu-start-audit.md`。

## 2026-11-04 17:01 实机结果

照片确认 `s=12/0 fw=100 ack=6 mem=5/80K cn=0 rst=0`，START 已接受，5 项分配共80KiB。
GMU 的4263页均通过，SID5/bank20仍挂接。cn0仅表示没有记录counter不可用回复，不证明计数器可用。
证据：`patches/run141/hardware-20261104-1701.json`。图中不包含各分配类型/flags，不从总量反推。
短时照片不证明长期健康，Run141没有GPU上下文激活或渲染。原镜像和源码快照保持不变。
