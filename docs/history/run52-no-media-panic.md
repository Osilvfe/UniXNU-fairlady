# Run 52：移除会主动终止启动的 UFS media 探针

Run 51 实机已经通过主 cache 签名注册，完成一个原生 16K/4K hash blob，并开始处理
`.01` 子 cache。屏幕中的 panic 并非新的底层错误，而是仍保留的
`native-ufs-probe=12` 触发 `mediaReportThread()`，最终执行 `panic("%s", gMediaReport)`。

该模式本来用于 IOMedia 枚举，不适合继续用户态启动。应保留它的诊断用途，但不能默认
沿用到回归镜像。NativeUfs 现有 `rootMode && !probe` 分支直接调用 `startRoot()`，
因此只移除 probe 参数即可；不需要删驱动、禁用 UFS、延长超时或修改 panic 返回值。

## 唯一运行时改动

从 Run 36 容器重新打包，沿用 Run 50 预链接内核和 Run 51 原始 20H392 trust bundle。
启动参数中只去掉 `native-ufs-probe=12`，保留：

```text
-v serial=0 debug=0x14e cpus=1 -enable_kprintf_spam kt_fixed_zones=240
native-ufs-root=1 sheng-pmgr=2 native-ufs-diagnostics=1
```

没有重新编译、增加源码或二进制绕过，也没有同时关闭既有 owner-init policy；保持单变量，
后续根据实机证据再移除不再需要的兼容路径。

打包工具增加 `check_boot_probes()`：普通回归默认拒绝任何非零 UFS probe 参数；只有
显式加 `--allow-ufs-probe-panic` 才允许复现这些可能主动 panic 的诊断模式。
测试覆盖正常 root/diagnostics、probe=0、12/13/14、十六进制及格式错误。

## 验证与产物

- 独立解析实际 Android v4/gzip，确认 Shim、UEFI FD、DTB、boot signature 不变。
- 独立提取全部 FAT 文件，与 Run 51 比较，仅 `EFI/UniXNU/unixnu.toml` 内容不同。
- TOML 解析确认参数列表恰好少了 probe=12；内核和 trust bundle 完全相同。
- FAT32 检查通过；6 项信任/打包测试、8 项配置和 12 项内核特征测试通过。
- 五项 prelink 资格仍保持 false，新的镜像 `hardware_tested=false`。

```text
UniXNU-fairlady-run52-no-media-panic-boot.img
80654336 bytes
SHA256 db8339108b774a4709f6fcffd89b72ef258aa1c1ebdf1051935994268bb4eeb3

kernel SHA256
24fbc76ee8eebcef7bf7f69d1567590d286564cb3e653d5c91961d2507879d5b

trust bundle SHA256
eb1475f643f45a974ebd40596f6e2b1cdf40205d2ca3c6094d774886099399c3
```

临时启动，不写分区：

```sh
fastboot boot UniXNU-fairlady-run52-no-media-panic-boot.img
```

诊断标题仍为 `RUN50 CACHE`，因为内核未改。完整缓存验签可能暂时没有新文字；
若较久没有变化，请同时记录等待时长。后续只根据新的实际 panic 或完成阶段继续定位，
不把 ready=1 误报成整个 shared cache 已通过，也不宣称已进入 launchd main 或 UI。

## 实机结果

照片 `2026-10-26-17-00-38-704.jpg` 已越过主动 media-report panic：
UFS reads=0x529f、failures=0，syscalls=0x133，完整 signing blocks=0x23bf9（146425），
ready=0x2a（42）。最后调用为 fd 42 的签名注册和 mmap 成功，随后打开并读取
`dyld_shared_cache_arm64.42.dyldlinkedit`，没有 `FIRST CACHE ERROR`。

新 panic 为 `memorystatus_jetsam_thread: no victim! available pages:3190`，
发生于 `kern_memorystatus.c:4203`，当前 ADT 请求的真实 owned window 只有 256 MiB。
42 个对象准备完成不等于所有缓存已通过或映射成功。下一轮针对实际内存预算，保留
jetsam 与全部签名检查，并精简已稳定阶段的诊断文字。
