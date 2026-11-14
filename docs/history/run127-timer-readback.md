# Run127：按Gen8实时AO接口读回

更新：2026-11-03。离线通过、实机待测；未操作手机。

## 15:14 实机结果

证据：`patches/run127/hardware-20261103-1514.json`。
`GMUCX s=4/0 q=0/1 r=0/0 t=1 hz=19200000 clk=100000/100000 reset=1`，
以及 `GMUM E=3 n=9 pg=162 cb=20 hw=162/162 sid=5 on=1`，CX、live AO、162页/SID5/HFI准备共同通过。
TOUCH仍T1/05、ATTN/r0/b1f，仅初始化/绑定通过，实际触点未证实。
RCG source仍XO，不是GMU475MHz/HUB150MHz；匹配Canoe源码要求CX/MX corner先行，
[Run128](run128-arc-rails.md)先建立板级默认ARC投票并串行化共享RSC，不提前升频/释放CM3。
以下保留发布时设计与离线结论，原镜像及原快照不改。

## 实机结论

Run126照片：`patches/run126/hardware-20261103-1456.json`。
触控T1/05、ATTN/r0、b1f：已越过AVDD、初始化并绑定HID，尚无实际触点/持续触控验收。
GPU为 `GMUCX FAIL s=3/27 q=0/1 r=0/0 calls=2 irq=0 reset=1`。
安全CX/CPU计数单调检查/播种完成，停在推进读回，尚未到固件上传和DDR准备；旧162页实测并未被否定。

## 源码根因与最小修复

同一15T厂商提交 `d447f713d6403f707a2910383495f4ada98cfa4d`：

| 用途 | 函数/寄存器 | GPU word索引 | GMU相对字节偏移 |
| --- | --- | --- | --- |
| 播种写入 | gen8_cx_timer_init / GPU_CX_MISC_AO_COUNTER | 0x27880/1 | 0x67200/4 |
| 实时AHB读回 | gen8_read_alwayson / GMUCX_AO_COUNTER | 0x1f840/1 | 0x47100/4 |

转换是 `(word << 2) - 0x37000`；GMU映射0x03d37000/0x68000。
gen8_read_alwayson明确要求AHB读使用GMU AO，而非播种对；本轮重新取得gen8_reg.h，与原厂商副本逐字节一致。
来源、原文SHA256和用途固定在 `patches/run127/timer-readback-source.json`。
Run126将播种口当实时counter，宿主模型也错误地将两接口合并，故没有发现此错误。
错误27不足以证明真实GMUCX AO停止；本轮也不预先宣称它已在硬件推进。

**内核功能只改读回的三个地址引用**：high/low/high改为0x47104/0x47100/0x47104。
播种写入、16样本校准、CPU单调检查、真实counter推进拒绝、SCM/init9、原中断状态恢复和reset1均不变。
触控全部源码保持Run126字节，不再修改已通过的初始化链。

## 回归与验收

模型明确区分seed与实时AO：seed读回静止、live随时间推进，禁止往live口写入。
使用原Run126序列在此模型复现错误27，验证live其实推进而旧读回不变；新版读对接口通过。
真正冻结的live仍返回27，不允许通过改判据掩盖故障。
原目标机器码正/负编译探针、SCM/触控/162页/HFI/UFS/HUD/panic的ASan/UBSan回归继续执行，
另执行来源审计、A8xx参考回归、源码/最终预链接early-alignment与镜像verify。

HUD仍六行，成功预期：

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

失败保留完整GMUCX；若方便轻点触控，实际触点看c/x/y，不把b1f当触控完成。
不释放CM3、不执行固件/HFI，不编程GMU/HUB频率或corner/DDR带宽，不启用GPU加速。
正确Run36 shim/UEFI/DTB、21H461根盘、ADT/trust/208项var、显示/按键/密钥库不变，
4GiB RAM/1GiB RAM Data、cpus=1及物理盘写入关闭不变；无真实SEP/数据加密。
旧Run113–126快照及Run124–126镜像哈希验证，运行资格仍false。

## 产物

```text
artifacts/current/run127/UniXNU-fairlady-run127-timer-readback-boot.img
90,501,120 bytes
SHA256 bed0425f66b4459b5d6a295c2650f8b13f1218f506b4be0d517cf11841d6e924
```

只换boot，无需重刷根盘。实机通过后继续匹配Gen8.2.1频率/电压角、带宽和完整boot前置，再释放CM3。
