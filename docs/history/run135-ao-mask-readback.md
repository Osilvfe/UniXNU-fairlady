# Run135：AO_HOST_INTERRUPT_MASK保留位误拒绝

## 13:47实测补记

167页/SID5保持通过，AO屏蔽和冷配置门槛已越过。GMUB s4/75/fw0/rst1/at3d7e070/v0，
表示CM3释放写入/回读0通过后，FW_INIT_RESULT等待100ms未就绪，失败路径再断言reset1。
不能将最终rst1解释为没有释放过；也不能把fw0直接当作固件未执行或DDR页表错误的证明。
尚未开始HFI。原HUD未保存复位前固件执行标记/真实SMMU故障，根因尚未确认。
对照厂商first_boot还发现主机时钟设置顺序偏晚；[Run136](run136-gmu-vendor-order.md)前移时钟并加强TCM回读，
同时在复位前保存只读现场，不宣称此顺序差异已经证实为超时根因。
证据 `patches/run135/hardware-20261104-1347.json`，原镜像/快照不覆盖。下文保留发布时结论。

更新：2026-11-04。Run134内存链实测通过，本轮修复读回契约；离线通过、实机待测。

Run134实机已通过NC访存、167/167页和常驻SID5；当前不是panic或固件超时：
`GMUB s=2/74 ... rst=1 at=3d8ec18 v=7f`，CM3尚未释放。
地址对应GPU基址3d00000+AO_HOST_INTERRUPT_MASK(word23b06)*4。
厂商irq_disable写UINT_MAX，但未承诺保留位全32位回显；旧代码要求ffffffff而误拒绝实际7f。

## 源码修复与安全边界

- 仍按厂商写AO mask=ffffffff，只把验证范围改为7f，必须bit0..6全部读1。
- 任一位缺失、写入被忽略或读回ffffffff（不可读）仍在CM3释放前拒绝。
- GICD只读禁用检查、GMU2HOST全屏蔽、AO故障mask29、旧事件清除、失败reset隔离均不变。
- 7f来自本机实测，不冒称厂商C定义了七位字段；具体来源和边界记录于 `patches/run135/boot-source.json`。
- 保留Run134全部NC修复、Run132时钟源码、167页/VRB/trace和完整Gen8配置/CM3/HFI真实请求应答。
  触控、显示、按键无变更，HUD仍六行，不新增刷屏探针。

## 镜像与观察

```text
artifacts/current/run135/UniXNU-fairlady-run135-ao-mask-readback-boot.img
90,505,216 bytes
SHA256 2e7e6d669c51e49a8dd30ddc392b69f933f49261012b442a87663a285797404d

GPU A840 gmu-hfi-ack fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<raw> e=0 rst=0 at=<address> v=<raw>
```

成功要求s7/0、fw100、h1、ack1、e0、rst0；d是原始查询结果，不是GPU渲染/频率测量证明。
若s4/75为FW等待失败、s5/76为HFI控制器等待失败、s6/80为请求应答等待失败；
这几种都已越过本次AO门槛。失败拍完整GMUB/GMUM即可，不需要长等。
其他错误70–85见 `patches/run133/README.md`；前置未执行时不能单看rst0认定启动过。

## 本地回归

先以新硬件模型运行旧Run134源码，精确复现s2/74/at3d8ec18/v7f且从未释放CM3。
新模型默认AO高25位RAZ、低7位RW，不再让普通map自动全字回显而掩盖错误。
逐个模拟bit0..6无法置1、完全忽略写入和不可读值，均验证拒绝；保留位不同回读可通过。
完整Gen8冷启动、真实ACK/错误/超时模型、NC目标Mach-O/实际IR检查及原触控/UFS/panic/PLL回归保持。

```sh
python3 patches/run135/build.py
python3 patches/run135/test.py
python3 patches/run135/hardware-audit.py
python3 patches/run135/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run135/build/fairlady/kernel/kernel.macho --report out/current/run135/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run135/prelink/kernel.prelinked.macho --report out/current/run135/analysis/early-prelink-alignment.json
python3 patches/run135/verify.py
python3 patches/run135/snapshot.py
```

离线构建/回归/封装核验通过，实机待测；未操作手机。源码relink/prelink，无二进制指令patch。
只换boot，不重刷21H461根盘；正确Run36 shim/UEFI/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入关闭保持。无真实SEP/数据加密，运行资格false。
尚无完整HFI perf/bw/feature/core-start、新AP DDR floor、secure SQE/AQE/CP提交或GPU加速。
原镜像/发布时快照不覆盖；实测证据在 `patches/run134/hardware-20261104-1336.json`。
源码入口：`patches/run135/README.md`。
