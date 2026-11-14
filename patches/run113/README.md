# Run113：panic 先捕获再重绘

Run111 实机 panic 只画出三色条和半个标题（见
[记录](../../docs/history/run113-panic-repaint.md)）。本轮不改 panic 触发原因，只把
panic 输出改成“先捕获文本、再绘制、之后持续重绘”，让任何一次刷新都能补全报告。

## 改动

- `panic_report[4096]` 静态缓冲：捕获模式只推进行列，不写像素；`clear_line()`/`glyph()`
  在捕获期间直接返回，避免 panic 生成阶段被慢速 framebuffer 写入拖住。
- 捕获到 `FORMAT (before printf)` 后立即 `panic_paint()` 一次，保持“格式化前可见原因”；
  生成完毕再整屏重绘，随后 halt 循环每秒重绘，重复绘制不清屏。
- 报告新增 `fb=VA/PA WxH s Pitch` 一行，用于判断显示驱动是否改过控制台 framebuffer。
- 三色条内画 12 格进度与最右完成块：格子数=已完成重绘次数，白块=最后一遍画到末尾。
  标记只写在已确认可写的条带区域，不碰屏幕底部。
- 报告内容、四行 HUD、触控（含 Run112 触点计数）、GPU `need-fw` 预检、固件与根盘不变。

注意：这是 panic 可观测性修复，不是已确认的 panic 根因修复；面板、framebuffer 映射与
绘制中断三种可能仍要靠下一次照片区分。

## 构建与验收

```sh
python patches/run113/build.py
python patches/run113/test.py
python patches/run113/hardware-audit.py
python patches/run113/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run113/build/fairlady/kernel/kernel.macho --report out/current/run113/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run113/prelink/kernel.prelinked.macho --report out/current/run113/analysis/early-prelink-alignment.json
python patches/run113/verify.py
python patches/run113/snapshot.py
```

宿主 ASan/UBSan 覆盖：格式化前实际 framebuffer 已含标题/caller/fb/原始格式串、
不整屏清屏、报告完整、重绘幂等、条带标记与完成块位置、超长文本截断。
其余触控/GPU/HID ABI/早期对齐/Run36 容器/FAT 回读检查与 Run112 相同并通过。
五项预链接资格仍 false，`hardware_tested=false`。

## 镜像

```sh
fastboot boot artifacts/current/run113/UniXNU-fairlady-run113-panic-repaint-boot.img
```

90,333,184 bytes，SHA256 `1d51b0a6434a43fc21c7cb7b24414b581ff06a5fde25425c0b7862fefbfb4e9b`。
**无需重刷 unixnu**。再次 panic 时等 10 秒以上再拍照，重点看标题/caller/`fb=`/`FORMAT`/
`MESSAGE` 是否齐全、条带点亮几格、最右白块是否出现。
