# Run108：15T触控启动与A840适配核查

前驱Run107已观察到按键报告，用户确认Hello后仍增长、可触发部分关机页。
本轮不再改按键，接入S3910触控初始化、原生13/4触屏身份和真实触点报告；实机待测。
GPU实际为Adreno840v2/Gen8.2.1，不套用A740驱动，本轮仍无GPU加速。

## 实现与边界

- `FairladyTouch.cpp`、`TouchStart.cpp`：RAM Data就绪且原按键/HID已启动后，显式`fairlady-touch=1`才在独立线程启动；初始化失败不阻断显示/按键。
- `TouchPlatform.h`：按实际DTB及Canoe vendor核对时钟、GPIO、SPMI v8、RPMh。VDDI是L4B_E0/1.8V；AVDD是**PMH0110_D SID3 GPIO9/PPID0x390**，不是音量键所在的PMH0101 SID1。
- SPI19/QUP4 SE0、GPIO48–51，TLMM真实GPIO基址0x0f100000；RESET159/ATTN158。默认9.6MHz/mode0，CS/word delay50/0。
- `upstream/GeniSpi.*`、`upstream/S3910.*`：固定上游PIO/SE DMA和TouchComm v1/v2实现；保留CRC、长度、重试及触点释放检查，不上传或刷写触控固件。
- FIFO关闭时试用SE DMA：8192字节真实owned、连续缓存维护；已有目标stream一律拒绝，独立SMMU bank不与UFS共享；DMA暴露后内存保留至重启。
- **尚无GPI DMA、触控热插拔/睡眠唤醒、实机坐标校准或边缘事件0x800适配**。SM8850若要求GPI，此路径可能超时，不能把SE DMA等同于已实现GPI。
- 原按键/显示/keystore归档、29个原生组件、init208、正确Run36固件、21H461根盘与安全初始化不变。无SEP/密码/数据加密保护，RAM Data重启丢失。

## 验收与测试

```sh
python patches/run108/build.py
python patches/run108/hardware-audit.py
python patches/run108/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run108/build/fairlady/kernel/kernel.macho --report out/current/run108/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run108/prelink/kernel.prelinked.macho --report out/current/run108/analysis/early-prelink-alignment.json
python patches/run108/verify.py
```

构建拒绝覆盖已有发布物。ASan/UBSan覆盖实际供电/时钟helper、实际读适配器、原协议/PIO/SE DMA模型、
实际触控SMMU前置拒绝逻辑与四行HUD；原生207槽编译/最终ABI、早期对齐和容器回读通过。
旧通用`smmu-test.cpp`与冻结helper在“已有stream能否迁移”上有一项不符，不记为通过；
失败日志保留为`analysis/legacy-smmu-fixture-failure.log`。本轮调用点本来就额外拒绝任何已有目标stream，
`touch-dma-test.cpp`直接提取并验证实际代码，不放宽旧断言来冒充验收。
原发布快照不覆盖，本轮源码/依据另存快照；详见[记录](../../docs/history/run108-touch-start.md)。

```sh
fastboot boot artifacts/current/run108/UniXNU-fairlady-run108-touch-start-boot.img
```

无需重刷根盘。拍完整四行，重点`TOUCH phase/r/v/n/b/h`；尝试轻点和上滑，电源页只尝试取消，不执行实际关机。
`b=1f`仅表示身份/绑定属性齐全，`n`仅表示内核接受报告，必须以实际界面响应验收；本轮不保证触控已可用或动画改善。

## GPU下一步输入

实际vendor的Gen8.2.1配置需要`gen80200_{sqe,aqe}.fw`、`gen80200_gmu.bin`、`gen80200_zap.mbn`。
已保存原配置和GMU/CP源码依据，不做GPU MMIO或固件上传，不伪装成A740。
下次自然返回已开启ADB的Android时可手动运行：

```sh
python patches/run108/collect-android.py --output out/current/run108/analysis/android-capture
```

仅只读采集输入能力、KGSL身份和上述固件；不重启、不刷写、不调用su、不写debugfs/电源/频率。
权限/缺文件/超时如实记录。不必为了采集打断当前触控测试；如目录已存在请使用新目录，脚本拒绝覆盖。

## 发布后实机补记：2026-10-31

照片读到`reply r=fffffffb v=fe n=1 b=1f h=1c10a5`；首头为v1 identify，已到运行轮询，
但0xfe是损坏包状态，不是idle。旧失败路径会发送空释放，n=1不能证明收到有效触点。
用户另反馈底部出现`panic **`后冻屏，未取得panic正文，不能归因于触控或GPU。
证据保存为`hardware-20261031-1738.json`；原发布物和快照不覆盖。
后继[Run109](../run109/README.md)修复已重现的v1协商尾部读长缺陷、区分f/n并优先显示panic原始原因，实机待测。
