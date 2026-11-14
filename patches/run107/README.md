# Run107：原生HID、15T实体键及旧采样停用

Run106用户反馈已显示Hello，但未观察到触控/按键响应，动画很卡。
本轮补齐原先28个可执行组件中缺失的原版IOHIDFamily及其事件驱动personalities，
加入按15T实际DTB适配的SPMI v8实体键，不同时启用触控或更换显示后端。
当前仍是单核CPU显示路径，没有GPU加速，停用旧探针不保证Hello动画流畅。

## 源码和边界

- `FairladyButtons.cpp`、`InputStart.cpp`：原生IOHIDDevice及异步晚注册，显式`fairlady-input=1`且RAM Data就绪才启动。
- `hid-abi.py`、`upstream/build-sheng-hid-input.py`：核对同版原生207槽、0xd0实例大小及实际绑定，最终预链接再次验收。
- `SpmiV8.h`：按SM8850 vendor实现核对v8 channel map/owner，唯一EE0映射；只提交observer读命令，不写PMIC配置。
- `PaganiPeripherals.h`：PON SID0/0x13的power与volume-up，SID1 GPIO6/0x8d的active-low volume-down，核对PMIC身份/模式。
- `upstream/Buttons.h`、`upstream/Reports.h`：固定Pagani输入描述符及按键语义，许可证同目录；不注入合成按键或Home映射。
- `quiet-probe.patch`：旧UI等待栈及lsd空间采样worker不再启动；`console.patch`取消旧snapshot调用，以KEYS替代SW5常驻行。
- `packer.patch`：新增原版HID与codeless事件驱动；原28组件、签名/根盘认证、208项var、RAM keystore及正确Run36固件不变。

16ms轮询、32ms防抖；读失败释放按键。只有实际找到下游事件驱动后才提交报告，返回成功才计数。
没有触控/GPI DMA、系统睡眠唤醒或热插拔实现；不盲套13T或小米的GPIO、供电、SMMU配置。

## 验证与使用

```sh
python patches/run107/build.py
python patches/run107/test.py
python patches/run107/board-facts.py
python drivers/BootProgress/Test/early-alignment.py out/current/run107/build/fairlady/kernel/kernel.macho --report out/current/run107/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run107/prelink/kernel.prelinked.macho --report out/current/run107/analysis/early-prelink-alignment.json
python patches/run107/verify.py
```

构建拒绝覆盖发布物，不能直接重复构建；已有报告位于`out/current/run107/analysis/`。
ASan/UBSan、实际DTB、编译/最终原生ABI、四行HUD、旧worker停用、早期对齐和boot/root容器均通过。
离线验收不代表实机输入成功。原Run106成品及发布快照保留不变。

```sh
fastboot boot artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img
```

无需重刷Run92的21H461根盘。只短按电源/音量，记录是否亮灭屏或出现音量UI，以及完整四行HUD。
KEYS的s5/b1/n增长不是单独的UI成功证明；初次全释放报告也可能使n=1。
触控仍未启用。来源、哈希、字段及后续边界见[本轮记录](../../docs/history/run107-hid-buttons.md)。

## 实机反馈补记（2026-10-31）

照片读到s5/r0、p/g489/529、v1001、m0/n3/b1；用户确认按键令n增加2，Hello后仍增长，
继而发现可以触发部分关机页面。证据见`hardware-20261031-keys-feedback.json`。
已取得真实采样/报告提交及用户报告的电源键到界面响应，不再按“按键全部无用”定位SPMI。
音量UI、关机页完整呈现、触控与Setup仍未验收；部分画面原因未知，不直接归因于GPU。
原发布镜像/快照与五项运行资格不改写；下一主线为15T触控，而非继续修改已读通的按键接线。
