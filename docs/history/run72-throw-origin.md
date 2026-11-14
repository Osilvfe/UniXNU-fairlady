# Run 72：直接读取原系统的首次抛出栈

Run 71 实机照片 `2026-10-27-22-33-38-718.jpg` 已取得原始异常：
`-[NSURL initFileURLWithPath:]: nil string parameter`。尚未证明空路径来自哪一个调用者。
原始 backboardd 有资源查找和 shared-system-container 路径，不能仅据异常文本任选一种修复。

匹配 UUID 的原始 20H392 CoreFoundation 中，`___handleUncaughtException`
在 `0x186eec478` 至 `0x186eec59c` 将 NSException 保存的首次抛出地址格式化到
`0x1dcdd48a8`，上限 8192 字节，格式为 `(%p %p ...)`。
之后写入崩溃注释的可能仅为 reason，因此 Run 71 的 abort 回溯不能替代抛出栈。
依据原始指令的分析工具在 `out/run72-analysis/cache.py`。

本轮只在原有同 PID、IRQ 开启、锁外的首次 BB/SIGABRT 退出采集时，
核对相同 cache UUID 后，额外有界读取该固定缓冲区最多 512 字节，解析前 12 个地址。
不扫描堆、不挂用户态 hook、不绕过 NSURL 异常、不创建猜测的资源或容器记录。
如果得到地址，原来四行 BB 面板显示 `BB throw` 的 PID、主程序基址、cache slide，
以及 `t0/t4/t8` 各四个地址；未取得时仍回退到 Run 71 的 reason 面板。
正常绘屏频率、总行数与异常/退出策略不变。本轮是定位版本，**尚未修复空路径**。

为缩短交付时间，复用未改动的 Run 69 对象，仅源码重编控制台并完整重链接。
针对性检查通过：抛出栈解析/UUID/边界、原崩溃注释、退出采集、实际 framebuffer 布局，
源内核与最终预链接的实际 ARM64 物理入口对齐，以及镜像解包回读。
相对 Run 71 仅 FAT 中 kernel 改变；Run 36 Shim/正确 UEFI/DTB/signature、
参数、ADT、原始 trust、RAM Data 种子保持不变。未做实机验证，不声称已进入 UI。
本轮不重复无关全量检查或大体积源码归档；构建命令与输入哈希保存于分析目录。

```text
UniXNU-fairlady-run72-throw-origin-boot.img
75,857,920 bytes
SHA256 5ca4df7a8bb5b730034707c43795d7b6c85c21389271c1e7b58957ceeb3f272f
source kernel 298444e20445fd720c6143f282b1b02e7528a72093b61089a141812b75714cef
prelinked     1854a467efdfea79c0bca7a6a255c420540f2fc259747f5823fff3336066b886
```

在父目录临时测试，不 flash：

```sh
fastboot boot UniXNU-fairlady-run72-throw-origin-boot.img
```

只需确认 RUN72，拍到 `BB throw` 与 `t0/t4/t8` 即可；无需等计时很久或连续拍摄。

## Run 72 实机补记

`2026-10-27-23-07-58-794.jpg` 已捕获 12 项首次抛出地址。
slide=`0x1d610000`，BB 主程序基址=`0x100549000`。
异常链确定经过 `BSSystemContainerForCurrentProcessPathProvider libraryPath`
和 `cachesPath`；主程序调用点为原始 `0x10001d854` 的 `cachesPath`，
不是前一轮待排查的图片资源查找或 RenderOverlay 保存路径。
原始字段及核对脚本位于 `out/run73-analysis/run72-throw-stack.json` 与 `symbolicate.py`。
更底层的容器请求为何失败，仍没有直接错误码；不将路径提供者的空值等同于已定位所有原因。
