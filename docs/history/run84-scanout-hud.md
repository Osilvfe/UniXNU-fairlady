# Run 84：显示交接后的三行定位 HUD

## 准确回执与边界

Run 83 用户最后确认：黑屏前 `ABI5 n=0`、`ABI74 n=x`；没有黑屏后的复制/回收数据。
这不能证明已经提交画面。原 ABI 计数只覆盖形状匹配的转换，正常面板也有约一秒的观察间隔。

源码里，成功的 blank swap 会真正填黑 GOP，表面复制也会交出控制台；两者都可能让旧面板消失。
目前只是可能路径，不把它写成实机已经验证的根因。没有屏蔽 panic 或假设是 jetsam。

本轮是**源码定位版，不是宣称已修复黑屏**，也不继续猜测或扩大 wire 字段。

## 三行 HUD

默认关闭 `XNU_FAIRLADY_SCANOUT_HUD`，本轮控制台编译明确开启。
成功复制回调之后绘制、原一秒 poll 在复制空档刷新；正常日志仍不接管 scanout。
显示格式如下：

```text
HUD copy=1/0 retire=1 sample=B:0 n=1
ABI5 n=1 map=1 reject=0 rc=0
ABI5 unknown byte=... value=...
```

无未知字段时第三行是原时间戳说明，不编造错误。

- `copy` 是复制观察回调累计数/最后返回值，不是全部成功帧数。`retire` 是原完成路径回调数。
  首次复制回调早于当次 retirement，`retire=0` 不能单独当作卡死；空档刷新会更新它。
- `sample=B:0` 来自后端明确的 blank 请求；`S:数字` 来自原后端的源表面非黑 RGB 像素采样。
  它是**最近一次有预算的源采样**，不是持续的当前屏幕扫描或完整 UI 证明；采样次数是末尾 `n`。
- 继续保留准确 `ABI5 map/reject` 和首次未知 offset/value；`map` 不等于复制成功。
  HUD 文字本身也不算用户态 UI 或非黑用户画面。

小字 2 倍字形、最多 80 列 × 3 行，带状区域为 x=12 起、y=168 起、最高 84 像素。
最多 80640 个对齐 32 位像素写入，约占 1216×2640 的 2.51%，不全屏清屏或重复扫描 IOSurface。
这是明确的诊断覆盖层，会遮住小块真实画面；不是零开销，也不在 exec/syscall 路径绘制。

复制开始/结束与 HUD 使用独立原子 gate；复制中不由 poll 绘制，HUD 中准备复制会走原有有界重试。
原后端重复 prepare 保持兼容。失败归还控制台，panic 优先接管并冻结；本设备仍 `cpus=1`，
不因此宣称现有单核控制台具备 SMP 资格。若复制内部长期不返回、面板关闭或其他写者覆盖，
HUD 仍可能不可见，不能将“没有 HUD”单独认定为某一个原因。

## 构建和检查

重编设备 adapter、原样的 Run 83 wire bridge 和控制台，完整链接/预链接/打包。
原 GOP 后端、original bindings、process probe 三个 archive 成员逐字节与 Run 83 相同；
没有修改 blank 填充、原 Apple 指令、selector 返回值、source buffer、swap 完成或 GPU/面板电源。

```sh
python patches/run84/build-source.py
python patches/run84/build-image.py
python patches/run84/test-observer.py
python patches/run84/verify-abi.py
python patches/run84/verify-container.py
python patches/run84/verify-services.py
```

- 实际 HUD 代码 ASan/UBSan：1216/960/360 宽度逐像素限定写入区域、字形解码、单 barrier、
  copy gate/重复 prepare/争用、失败返回、poll 空档与 panic 冻结通过。
- 实际 adapter 回调抽取执行 ASan/UBSan：失败不通知成功、字节数/错误值、blank/surface/未知标签、
  64 位采样与输出缓冲边界通过。没有新增源表面全帧读取。
- 实际 wire ASan/UBSan、原时间戳指令串联与四个原 dispatch 正负对照保留；
  十一项原控制台回归和源内核/最终预链接的 MMU-off 对齐检查通过。
- 独立 Android/FAT 回读只改变 kernel；正确 Run 36 Shim/UEFI/DTB/signature、ADT、参数、
  原 trust、RAM 种子、512 MiB owned RAM、真实 Sandbox/AppleMatch 和 28 组件均保留。
- HUD opt-in、无重复 archive 成员、无早期运行时 helper、原对象与当前源码哈希核对通过。

报告在 `out/run84-analysis/`，仍依赖准确历史对象和用户目录工具链，不宣称全新 checkout 重建。
Run 83 adapter/控制台修改前源码在 `out/run83-analysis/source-snapshot-before-run84.tar.gz`。
发布时尚未实机测试；下节补录实机回执。原五项未资格状态不变，没有操作手机或设备分区。

## Run 84 实机补记：2026-10-28 17:48

照片 `2026-10-28-17-48-58-317.jpg` 可辨认：

```text
HUD copy=3/0 retire=3 sample=B:0 n=3
ABI5 n=3 map=3 reject=0 rc=0
ABI5 7 timestamps kept; unknown fields refused
```

三次匹配请求均完成转换，未被桥接器拒绝，最近返回 0；已有三次复制观察与三次原完成路径观察。
最近一次采样来自明确 blank 请求，非黑像素为 0。`n=3` 是累计采样数，不能证明全部三次都是 blank；
最新 `rc=0` 也不是每次历史返回值的完整记录。尚无非空白 UI 首帧证据。

这已足够停止继续猜测时间戳字段。现有三行 HUD 的盲区是交接后看不到 BB/SB 的首错、退出及等待栈；
[Run 85](run85-ui-waits.md)恢复这些只读证据，并复用独立线程采样 SB/BB/RunningBoard。

## 镜像与回执

```text
UniXNU-fairlady-run84-scanout-hud-boot.img
76,877,824 bytes
SHA256 9e972b031e7ca205781316ad7ef200dbb908cab3261aec644b2470f10ff4b820
source kernel 820627781cdec962b336bb5550e3a36cfbc3c72c89224de986519824744e2940
prelinked     74d0a92aa7264c51fcd0b7fe4995236090c2a00d1d87f656a8e214e610c7044c
```

父目录临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run84-scanout-hud-boot.img
```

黑屏后优先拍三行 HUD；若连 HUD 也没有，明确反馈这一点，并尽可能拍黑屏前最后一屏。
不凭原来的 `ABI74` 或黑屏本身宣称首帧，不需要只持续空等数分钟。
