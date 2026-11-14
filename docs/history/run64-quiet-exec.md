# Run 64：exec 阶段仅记录 RAM

## 反馈与修复

Run 63 试启动后，用户反馈超过 100 秒仍在输出 exec，随后确认绘屏明显拖慢启动。
后续文字反馈到 `43a` 仍在执行二进制。如果指顶部 `alive ticks`，当前代码按十六进制
显示，该值是 1082 次定时观察，约 18 分钟；它不是 exec 成功次数或服务健康证明。
当前没有新的 panic 照片或逐进程运行记录；持续出现 exec 也可能包含服务重启，
不能仅凭时间和滚动日志判定 watchdogd 已正常退出。最近有 PC/FP 直接证据的故障
仍是 [Run 62](run62-watchdog-compat.md) 的 PMU 匹配断点。

Run 63 已精简 panic，但普通进程阶段 hook 仍调用 `boot_progress_stage()`，
每次 load_machfile、MAC policy 和签名阶段都同步绘屏并执行屏障。
本轮将设备 `drivers/BootProgress/BootProgress.c` 的 `boot_progress_process_stage()`
改为仅更新原有 8×80 字节 RAM 环形记录，保存调用时的进程名、PID 和阶段。
保留已有 busy 保护及 panic 冻结；panic 的 `last:` 读取最新记录。
本轮没有实机计时，暂不量化该开销占总启动时间的比例。

低频关键阶段和原有内核日志仍显示，顶部每秒更新的 `alive ticks`、可用页数与
owned memory 行仍保留。停止逐次 exec 输出后，旧行可能长时间留在屏幕上；
应结合顶部计数和后续错误判断状态，不能只根据旧 exec 文字判断卡住。
版本标题更新为 `/ RUN64`，沿用 Run 63 紧凑 panic 页面及整数 PMU 属性。

## 验证与现场

- 连续 1,000 次 hook 调用：framebuffer 逐字节不变、光标不变、绘屏屏障计数不变，
  RAM 环形记录正常前进；panic 后不再更新记录。
- 实际 framebuffer 解码确认 `last:` 包含 `watchdogd[50]` 与 exec 阶段；
  1216×2640 和 960×1920 下当前现场重放均为 22 行，长文本预算及冻结测试通过。
- console、user-trap、panic-layout 的 ASan/UBSan 编译执行、真实 XNU panic wrapper
  及新树 owner boot-manifest 检查共 8 条命令通过。
- 独立新树源码构建、预链接成功；实际编译进程 hook 只有格式化和 RAM 写入，
  无绘屏调用或 DSB。从 boot.img 独立回读确认相对 Run 63 仅 FAT 中 kernel 改变。
- Run 36 的 Shim/正确 UEFI FD/DTB/signature、512 MiB window、原始 trust、配置、ADT
  及 RAM Data 种子保持原值。FAT32/APFS 与固定 RELEASE loader 的 ARM64 parser 检查通过。

五项预链接资格仍为 false，Run 64 待实机验证实际提速和后续停止点。

现场为 `out/run64-{build,prelink,image,analysis}`，使用当前 dirty controller 和用户目录工具链。
archive cache 首次复制时新树尚未建立，复制未执行；bootstrap 自行完成依赖准备，
按既有流程生成新树 owner archive 后完整构建成功。
封装首次缺少 mtools PATH，补入 `$HOME/.local/bin` 后完成，最终回读报告为成功版本。
精确命令见 `out/run64-analysis/{prelink,pack}-command.json`，源码归档见 `patches/run64/`。
构建树的组件仍是当前工作区的符号链接，分析旧版本须用对应归档、哈希和编译产物。

## 产物与启动

```text
source kernel SHA256
869f5055d94063bb23a6e195a6880f231e19f2508541f4f2b36697bd4f29a1d5

prelinked kernel SHA256
50abac2aaebbba4587c1835e18f6068c767ceea4034f729d9419f22db5660ec8

UniXNU-fairlady-run64-quiet-exec-boot.img
75,046,912 bytes
SHA256 0c6db63a7ab71c883388bd97a0c5dd65099d63f9e6c7e7dd1be1a4ce4a2cfa88
```

在父目录 UEFI 临时启动：

```sh
fastboot boot UniXNU-fairlady-run64-quiet-exec-boot.img
```

不 flash，不写设备分区。确认 `/ RUN64` 后观察顶部计数和下一处关键输出；
若出现 panic，保留 MESSAGE、进程名、PC/FP 及当前状态。
