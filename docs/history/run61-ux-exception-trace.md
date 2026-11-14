# Run 61：确认实际镜像与 watchdogd SIGTRAP 路径

## 实机结果（2026-10-26 23:42）

照片 `/home/osilvfe/Downloads/2026-10-26-23-42-40-576.jpg` 显示固定 `/ RUN61` 标题，
确认加载了本轮镜像。critical/exit/UX hook 均命中：`watchdogd[107]`、namespace 2、
status/code 5；UX exception=6、signal=5、code=1、subcode=`0x100eb01d8`。

首个 watchdogd 快照为 PID 50、PC/LR=`0x1010521d8`、instruction=`0xd4200020`（BRK #1）；
FP 链为 `0x10104c4f0`、`0x10104e494`、`0x1e3a30344`、0。两个进程的 ASLR 分别归一到：

```text
0x1010521d8 - 0x1047000 = 0x10000b1d8
0x100eb01d8 - 0x0ea5000 = 0x10000b1d8
```

原始 20H392 `watchdogd` SHA256 为
`7951d706d73f906b5e0a139b09c05982385469b46e872d75da5da53c1fc4b1e1`，
保存在 `out/run60-analysis/watchdogd`，反汇编为同目录 `watchdogd.disassembly`。
`0x10000b1d8` 正是字符串
`connect_to_kext() unexpectedly failed - unable to lookup watchdog KEXT service`
之后的 `__os_crash`/BRK。调用链为 main `0x100007490` → connect `0x100005408` →
`IOServiceMatching("IOWatchdog")` → `IOServiceGetMatchingService` 返回 0 →
物理机分支 `0x1000054ec` → crash。两帧分别归一到 `0x1000054f0`、`0x100007494`，
与原指令吻合。因此本轮已确认当前根因为缺少可发现的 `IOWatchdog` 服务。

RAM Data 仍为 stage=4、status=0、RO=0、ready=1、writes=`0x7c`、failures=0、dirs=`0x20`。
下一轮源码兼容实现和依赖验证见 [Run 62](run62-watchdog-compat.md)。

## 照片结论

以下内容是 Run 61 发布时对上一张照片的记录，以上述 23:42 实机结果更新其待验证状态。

最新照片为 `/home/osilvfe/Downloads/2026-10-26-23-14-39-441.jpg`。可读到：

- 标题仍为 `OnePlus 15T / XNU PANIC`，没有本轮固定的 `/ RUN61`；
- `watchdogd[107] exited -- exit reason namespace 2 subcode 0x5`；
- RAM Data 为 stage=4、status=0、RO=0、ready=1、writes=0x6d、failures=0、dirs=0x20；
- 最后阶段仍是 `exec load_machfile enter`，root stage age 为 0x3e 秒；
- 没有 Run 60 预期的 STOP、FIRST/TARGET USER BREAKPOINT、PC/LR 或 FP chain。

因此这张照片继续证明 watchdogd 因 signal 5（SIGTRAP）退出，但不能证明手机实际加载了
Run 60，更不能用“没有断点区”判断 Run 60 hook 没有执行。Run 61 首先消除这个版本不确定性。

## 源码诊断改动

Run 61 不加入 watchdogd 名称绕过，不屏蔽关键进程退出，也不修改用户态程序或异常返回状态。

- panic 标题固定为 `OnePlus 15T / XNU PANIC / RUN61`；早期异常和启动顶行也带 `RUN61`；
- `proc_prepareexit` 记录所有最后退出的进程、PID、status、reason namespace/code；
- 现有 critical-process 路径显示 `CRITICAL HOOK` 与内核生成的原始退出前缀；
- `handle_ux_exception` 在翻译出 UNIX signal 后调用源码 hook；只保留 signal 5，显示 Mach exception、signal、code/subcode；
- 原断点 hook 先保留任意进程的首个用户断点；如果稍后命中 watchdogd，则覆盖成
  `TARGET USER BREAKPOINT`，仍只执行有界 `copyin/copyinstr` 和最多 6 个 FP 链帧读取；
- 所有显示状态在 panic 冻结后保持不变；异常投递、saved state 和原进程退出逻辑继续执行。

对应实现为 `drivers/BootProgress/BootProgress.c`、
`drivers/BootProgress/Test/user-trap.c` 与 controller 的
`out/linux-controller/patches/xnu/zzz-boot-progress.patch`。本轮只增加观测，不声称已经确认
watchdogd 的 BRK 指令、缺失 `IOWatchdog` 服务或其他用户态根因。

该发布时结论现已由本页开头的实机 PC、调用链和原程序字符串证实为缺少服务。

## 构建与预链接

独立 `out/run61-build` 使用同一 pin feed 和用户目录 Linux 工具链重新构建，最终 kernel 命令
退出码为 0。最终 Mach-O 中的真实符号为：

```text
_proc_prepareexit                  fffffff00b5917b8
_handle_ux_exception              fffffff00b63bad8
_boot_progress_user_breakpoint    fffffff00b85b394
_boot_progress_critical_exit      fffffff00b85b7b8
_boot_progress_exit               fffffff00b85b81c
_boot_progress_ux_exception       fffffff00b85b894
```

反汇编确认 `_proc_prepareexit` 调用 `_boot_progress_exit`，源码内核包含两个固定 `RUN61`
标题。预链接直接使用当前 controller 的 `kits/XnuPrelink/emit_prelink.py`，而不是已撤回的
Run 37 wrapper：15 个原始 21H461 组件、30,259 个 bindings、slide=-0x1000000，AMFI early
initializer 为原地址 0xfffffff005ab4ae0。原组件 executable bytes 未改。

预链接报告仍真实保留：

```text
images_modified=false
instruction_relocation_complete=false
abi_qualified=false
register_dataflow_qualified=false
loadable=false
runtime_qualified=false
```

这些 false 没有被改写；镜像仍是受控 bring-up 候选，不是生产级已资格内核。

## 封装与验证

打包从 SHA256 为 `8fc78049...` 的 Run 36 外层基线开始，沿用 Run 60 参数：

```text
sheng-pmgr=2
native-ufs-diagnostics=1
-apfs_shared_datavolume
sheng-data-persist=0
```

同时移除 `-enable_kprintf_spam`，不加入 `native-ufs-probe=12`。继续复用 Run 58 的 32 MiB
RAM Data；不启用物理持久化、设备日志、reset 或 keystore 状态替身。

独立解析最终 Android v4 镜像并解压 gzip，确认除 header 的 kernel_size 外，Run 36 header
不变；Shim、正确 fairlady RELEASE UEFI FD、原厂 DTB 和 boot signature 逐字节相同。
从实际镜像 FAT 回读的 `kernel.macho` SHA256 与预链接候选相同，并能读取到两个 `RUN61`
标题。原始 20H392 trust、ADT、配置和 RAM Data seed 哈希保持不变。

主机检查结果：

- console 与 user-trap 的 C/ASan/UBSan/Werror 测试通过；
- 真实 XNU panic/with_options/with_data 包装入口测试通过；
- 15 项配置、5 项 ADT、12 项 kernel feature、7 项 trust 回归通过；
- 真实 DarwinBoot ARM64 ADT parser 接受 512 MiB window 与 RAMDisk 占位符，拒绝 3 个非法窗口；
- owner boot-set publisher 的正控和 12 个 fail-closed 场景通过；
- FAT32 只读检查通过，实际提取的 APFS seed 经本地 `apfsck` 返回 0，并与 Run 58 逐字节相同。

报告保存在 `out/run61-analysis/`，主要包括 `container-validation.json`、
`firmware-parser.json`、`owner-boot-manifest.json`、`{source,prelink}-features.json`、
`regressions.log` 与实际 FAT/APFS 检查日志。打包报告为 `out/run61-image/boot.json`。

## 候选与下一张照片

```text
source kernel SHA256
eef26f539c0b3acaff115b03c99ef0f2111af96f264ed489cfa1d068126c83c3

prelinked kernel SHA256
80a6eb39a1567504032e3783ea8185e6598f8ae747952660df21deb54fb42aaf

UniXNU-fairlady-run61-ux-exception-trace-boot.img
75,046,912 bytes
SHA256 2fccb270bdc672ba8e731641ae0104012ed89db15829de22345f095958dc36c0
```

仅由用户在父目录临时启动，禁止 flash：

```sh
fastboot boot UniXNU-fairlady-run61-ux-exception-trace-boot.img
```

下一张照片先确认标题含 `/ RUN61`。若仍为 watchdogd panic，请完整拍到 `CRITICAL HOOK`、
`EXIT HOOK`、`UX EXCEPTION` 与 `FIRST/TARGET USER BREAKPOINT` 区域；根据实际出现的最早 hook
决定修复用户态断点来源、服务依赖或内核异常路径，不能先假定缺失硬件 watchdog 就是根因。
