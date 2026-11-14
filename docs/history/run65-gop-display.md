# Run 65：GOP 接入原始 MobileFramebuffer

## 方向与当前证据

Run 64 用户反馈只有存活计数，到 `11a` 仍无新信息；若指顶部十六进制计数，则为
282 次定时观察，约 4 分 42 秒。这证明部分内核调度继续执行，不能证明关键服务已稳定。
用户随后明确要求推进显示与图形，本轮转为显示后端接入，没有发布 exec 摘要版本。

上游文档记录同为 SM8850、iOS 16.7.16 的 pandora 已有 CPU 显示与实验性 Adreno 840
首帧结果。其实现与本工程不同，只作为同 SoC 的参考。本轮沿用本工程的原始
21H461 IOMobileGraphicsFamily/IOSurface 和上游 GopFramebuffer 后端，不替换系统 IOSurface。

后续实机文字反馈为 `DISPLAY stage=10 clients=1 ... status=ffffffff`，状态持续不变。
这确认 backend start 已返回成功，且至少进入一次用户客户端请求；尚未采到打开返回值。
`status` 是复制返回值，`ffffffff` 是初始哨兵，不是已确认的复制错误。
用户没有提供完整 copies 数字；目前仍无实机首帧证据。后续定位见 Run 66。

## 源码接入

新增 `drivers/Display/FairladyDisplay.cpp`、ABI 模板和 `scripts/build-fairlady-display.py`。
后端直接使用 controller 中固定 `cf3b42979a9c44219e7bb149543e6fc3388b58ed` 的
`GopFramebuffer/NativeLegacyDisplay.cpp`。生命周期与 ABI 声明参考 sheng
`08cde20edc3254ed6f7df8d0f5384fb887786e8f`，未接入其 SM8550 外设和电源寄存器操作。
详细来源与许可见 [设备显示接入说明](../../drivers/Display/README.md)。

构建器逐项检查原始 family 的完整可执行段 SHA256、构造继承链、358 项虚函数表、
九个抽象槽、实际编译后的 override 集合、IOSurface getter 与刷新/完成调用位置。
原始 MobileGraphics 可执行段 SHA256 为：

```text
2e044ee68c1650397e1435234ca6459206262e4c7ed709cb7131c6f664f9bd9b
```

原始 class 导入和 getter 使用构建器校验后的链接别名；没有更改原始 Apple 指令或 vtable。
新建子类的 initializer 从自动初始化数组移除，在原始 family 加载后调用。
运行时分配前再次检查原始 Legacy metaclass 的 `0x18a0` 实例大小。
这是受检的源码 ABI 适配，完整 ABI 与运行资格仍未通过。

启用已有 `XNU_NATIVE_LEGACY_DISPLAY` 接线，复用 controller 中的
`offline-component-load-probes.patch`、`offline-legacy-start.patch`。
IOBSD 发布后等待 IOSurfaceRoot，最多五秒；随后从实际 `PE_current_console` 创建
GOP 内存资源，挂到已有 `/arm-io` 下并启动显示。分辨率和 stride 取自固件，
显示 scale=3 为逻辑 UI 比例。vsync 使用工作循环上的 60 Hz 定时通知，不是测得的面板 vblank。

显示服务经原始用户客户端接收 IOSurface，CPU 路径按校验后的 BGRA 布局复制到 GOP，
通过原始完成路径回收 swap。首次复制前 BootProgress 让出屏幕：正常日志和心跳不再绘制，
RAM 观察记录继续保留；复制失败可归还控制台，panic 仍能接管并冻结。

本轮没有启用 Adreno 840、Vulkan/Metal 或亮度控制。当前成果是接通 CPU 显示后端，
下一阶段须在实机确认显示服务、客户端和首帧，再推进 GPU 的供电/固件、GMU、SMMU 和提交链路。
不能把导入原始图形 family 或发布显示服务当作 GPU 加速完成。

## 镜像变化与验证

预链接保留 Run 64 的原有 15 个组件，新增 MobileGraphics 与 IOSurface 及其依赖后共 26 个。
各组件可执行段保持原始字节，AMFI initializer 与五项 false 资格标志继续保留。
独立从最终 boot.img 回读确认，仅 FAT 中的 kernel 和 `unixnu.toml` 改变。
正确 Run 36 Shim/UEFI FD/DTB/signature、512 MiB window、原始 trust、ADT 和 RAM Data 种子不变。

新增的参数如下，原有根盘与 RAM-only 参数保留：

```text
offline-mobile-graphics-load=1
offline-legacy-register=1
offline-legacy-gop=1
offline-legacy-phase=4
offline-legacy-unit-scale=3
offline-legacy-pm=1
offline-legacy-validate=1
offline-legacy-transfer=1
offline-legacy-cpu-present=1
sheng-vsync=60
```

- 新后端和设备适配代码通过实际 ARM64/iOS17 `-Werror` 编译，完整内核链接成功。
- 首次链接发现两个 GPU early-retire 计数器已由上游定义，本地重复定义已移除。
- 14 条主机检查通过，覆盖原 framebuffer/map、异常 hook、真实 panic wrapper、显示
  ownership 交接、失败返回、panic 取回、上游 swap/buffer 边界、配置、watchdog 和 owner manifest。
- 当前现场重放含 DISPLAY 状态后为 23 行，1216×2640 与 960×1920 均不截断。
- FAT/APFS 只读检查、固定 RELEASE loader 的 ARM64 ADT parser 和原生签名特征检查通过。
- 最终实际编译记录确认 display=1、原 watchdog alias=1；新类只在其原始父类可用后初始化。

独立现场为 `out/run65-{build,prelink,image,analysis}`，另有
`out/run65-display-reference/` 作为 builder 的 ABI 输入。后者基于 Run 64 内核，
只用于检查原始组件，不能冒充本轮待测镜像。
`XNU_DISPLAY_REFERENCE` 必须指向这个输入：

```sh
export UNIXNU_DEVICE="$PWD"
export UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain"
export XNU_PMGR_REFERENCE="$PWD/out/run41-prelink/kernel.prelinked.macho"
export XNU_PMGR_ORIGINAL="$PWD/out/ipsw/21H461/kernelcache.decompressed"
export XNU_DISPLAY_REFERENCE="$PWD/out/run65-display-reference/kernel.prelinked.macho"
export PATH="$HOME/.local/bin:$PATH"
python out/linux-controller/unixnu kernel -D "$PWD" --out out/run65-build -j 8
```

新树的初次 owner archive 仍按已有显式命令生成。精确预链接、reference 和封装命令分别
保存在 `out/run65-analysis/{prelink,display-reference,pack}-command.json`。
源码与增量在 `patches/run65/`，包括本轮使用的上游后端副本与许可；现有 dirty controller
和历史输入仍须保留。这不是完整的新 checkout 一键构建包，没有提交或上传。

## 产物与实机检查

```text
source kernel SHA256
6fb24e4533f1f8aab3749d1fcc456cfbcaab70b7e076741dbefd8f7a52e87646

prelinked kernel SHA256
fc4089fbb4c019888d587b6e921b37067b03faaa624cbf1c692bedb29140ad0c

UniXNU-fairlady-run65-gop-display-boot.img
75,853,824 bytes
SHA256 4176c1a499bf5c65f5c182c61c1f57619cfdf56df305fcd7dc9455be7635f1bf
```

在 UEFI 目录临时启动，保留旧镜像：

```sh
fastboot boot UniXNU-fairlady-run65-gop-display-boot.img
```

先核对 `/ RUN65`。首帧前顶部显示 `DISPLAY stage/clients/copies/status`：
stage=10 表示 backend start 返回成功；clients 是用户客户端请求次数，不能单凭它认定打开成功；
copies 是复制尝试次数，status 是最后一次复制返回值，0 表示该次成功。
首帧交接后日志和心跳停止绘制是预期行为，不能仅凭计数停止判断卡死。
黑屏可能是空白首帧或后续链路停止，需要保留出现黑屏前的状态；出现 panic 则记录完整紧凑页面。
