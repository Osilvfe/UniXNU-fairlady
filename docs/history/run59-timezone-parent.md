# Run 59：补齐原始 tzinit 所需的 Data 父目录

## 最近实机与错误归属

Run 58 照片 `2026-10-26-22-25-44-388.jpg` 已确认原始 Apple APFS 可写挂载
32 MiB RAM Data、31 个目录初始化及真实 RAM 写请求成功。keybagd 输出
`DEVICE HAS EPHEMERAL DATA VOLUME, SKIP INIT`，不是继续加载失败的 system bag。
新停止点为 `tzinit[17] exited ... (signal 0, exit status 2)`。
Run 57 的 reboot/vnode 清理错误依然未修复，但本次并不是该错误。

核对原始 20H392 OS 后发现，Run 58 的新建空 Data 骨架遗漏了
`/private/var/db/timezone`。原 OS 中该目录为 0755、UID/GID 都为 0；挂载新的
Data 后，底下只读 OS 的原目录不再是可用的 Data 父目录。
这是我们初始化骨架的遗漏，不应靠修改 tzinit、伪造完成标志或关闭服务来绕过。

## 原始程序与受控复现

从实际 OS 提取的 tzinit 保存在 `out/run59-analysis/tzinit`，126,640 bytes：

```text
SHA256 1e13c6f7c32b810a043a5e28dccc1d24ddf83b69ddc3323d500d3aefa91ff9ef
TimeZoneUpdates-81.4 / minimum iOS 16.7
```

原程序没有 mkdir 导入。原始 `0x100004f04` 安装分支先 unlink，再将
`/var/db/timezone/zoneinfo` 链到 `/usr/share/zoneinfo.default`。
缺少父目录时 symlink 得到 ENOENT=2，并由原始辅助函数抛出相同 errno。
最后 fallback 的 catch 分支 `0x10000717c` 对 1..255 的 errno 调用 exit(errno)。
原 OS 的 zoneinfo.default/+VERSION、America/Los_Angeles 及 ICU 输入都存在。
目录及权限证据见 `out/run59-analysis/original-timezone-directory.txt`。

新增测试：

```sh
python scripts/test-fairlady-timezone-init.py out/run59-analysis/tzinit \
  --report out/run59-analysis/tzinit-branches.json
```

执行固定 SHA256 原程序的 ARM64 指令，外部 libc++ 对象构造/销毁、异常运行时和
warn/exit 是显式替身，unlink/symlink 操作临时主机文件系统：

- 无父目录：原始安装分支得到并抛出 errno=2。
- 仅添加原始空目录：原程序成功创建自己的 zoneinfo 链接；重复安装也成功。
- 父路径为普通文件：原程序仍拒绝并抛出 ENOTDIR，不吞掉错误。
- 单独进入真实最终 catch：errno=2/30 分别 exit(2)/exit(30)；errno=0 仍 rethrow。

测试没有执行完整 tzinit、C++ 异常展开或原生 Apple APFS；最终 catch 是单独入口，
不把两个片段冒称成已验证的完整调用链。此结果强烈支持目录遗漏解释，
但没有本机 tzinit stderr，也尚未证明新镜像实机已越过该停止点。
测试地址仅用于解释原程序，不用于修改镜像或执行固定偏移二进制补丁。

## 唯一运行时改动

`patches/run59/zzzh-owner-data-timezone.patch` 只有一行新增：

```c
{"/private/var/db/timezone", 0755, 0, 0},
```

沿用 Run 58 原生 mkdir/lookup/setattr 和错误处理，挂载验证后、launchd exec 前创建。
总目录数从 31 变为 32。只创建空目录，**不预造 localtime/zoneinfo 链接**，
不写密钥、用户记录或 Setup 标记。tzinit 保持原始程序和签名，自行完成初始化。

controller 增量 `patches/run59/controller-timezone-parent.patch` 让幂等构建时先撤销
本补丁，再撤销基础骨架；随后仍按原有文件名顺序重新应用。
已在临时副本验证增量与实际 controller 相符，没有改动旧 Run 58 树。
实际两轮已跟踪 XNU 源文件只有 kern_exec.c 不同；反向移除这一行后逐字节相同。
配置及双卷 owner manifests、签名、trusted keys、headers、hashes 均与 Run 58 相同。

没有添加 syscall 输出、日志观察器或调试刷屏；全屏、无 logo、向下覆盖、panic 冻结不变。
不调整 jetsam：照片的 available 高于 critical，不能只凭 free 少就判断内存耗尽。

## 构建与打包

使用带必要本地修改的 `out/linux-controller`，不是设备旧 wrapper。
从同 pin 干净 feed 和外部头文件准备独立 `out/run59-build`，不复用 Run 58 object。
首轮引导编译建立记录后，在缺 owner archive 处按预期停止；随后使用既有双卷输入及
本地开发 owner key 生成 archive，再次 kernel 命令最终退出码为 0。
编译记录实核对 DATA_MOUNT=1、DATA_SKELETON=1、RAM_BLOCK=1、SHENG_BOOT_POLICY=0。

```sh
export UNIXNU_DEVICE="$PWD" UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain"
export XNU_PMGR_REFERENCE="$PWD/out/run41-prelink/kernel.prelinked.macho"
export XNU_PMGR_ORIGINAL="$PWD/out/ipsw/21H461/kernelcache.decompressed"
python out/linux-controller/unixnu kernel --out out/run59-build -j 8
```

owner archive 命令和首次准备的输入沿用 Run 58；执行记录保存在
`out/run59-analysis/{kernel-bootstrap,owner-build,kernel-final}.log`。
预链接仍为同 15 个原始组件、slide=-0x1000000、原 AMFI early initializer，
与 Run 58 的组件列表完全一致。原生两个非空 executable 段预链接后逐字节保持。
五项预链接资格仍全为 false，不因这次小修复而提升资格。

打包参数与 Run 58 完全一致，仅替换 kernel/prelink/PMGR report 及输出路径。
继续使用 **同一个** `out/run58-data/ram-data.img`，不重新生成 UUID 或 APFS 内容。
RAM-only 参数 `-apfs_shared_datavolume sheng-data-persist=0` 保留，
不加入 sheng-log、reset、AKS 或持久化设置。
不改只读根盘，不放宽 Data provider/mount 校验，不装 keystore 状态替身。

## 验证与产物

- 原始 tzinit 指令分支测试通过；32 目录实际源码的 C/ASan/UBSan 测试通过，
  保留权限、所有者、已存在、各 API 失败、类型/mount 拒绝和 vnode put 配对检查。
- keybag 分支/写入 observer、vnode fail-closed、registered-port MIG、只读联合根、
  cache observer、owner boot-manifest 正负控、实际 framebuffer renderer/panic 入口通过。
- 15 项配置、5 项 ADT、12 项 kernel feature、7 项 trust/打包回归通过。
  完整成功运行见 `regressions.log`。首次 console 编译漏给字体 include 路径，
  在正确包含原始 DiagFont.h 后重跑通过，未修改字体或 renderer 来迁就测试。
- 独立解析实际成品 Android v4/gzip/DTB，直接比较 Run 36 外层，
  Shim、正确 fairlady RELEASE FD、DTB、签名及除 kernel_size 外的 header 全相同。
- 从 Run 58/59 实际镜像分别提取全部 FAT 文件：**只有 kernel.macho 变化**，
  配置、ADT、原始 20H392 trust、RAM Data 种子均逐字节相同，无新增文件。
- FAT32 只读检查、提取 Data 的 apfsck、固定 DarwinBoot 的实际 ARM64 ADT parser
  正负控通过；parser 测试不运行 UEFI allocator。Run 58 已确认的实机 Data 挂载
  不等于 Run 59 已实测，更不等于图形界面或生产级安全存储通过。
- 上游 sparse/旧 Data mount 主机 fixture 的限制仍以 Run 58 文档为准；
  本轮未修复或声称原样通过这些无关旧测试。输入依旧为 dense RAMDisk。

报告位于 `out/run59-analysis/`：`tzinit-branches.json`、`source-inputs.json`、
`container-validation.json`、`firmware-parser.json`、`owner-boot-manifest.json`、
`{source,prelink}-features.json`。打包报告为 `out/run59-image/boot.json`。

```text
source kernel SHA256
7138ecf490740d1d0b060d899d821a308748d0012ac995fbac37efd54b49592d

prelinked kernel SHA256
f0e8a1fe37f3a71c157520dc4f1203989e8600739abb562c4284a1f58e65efe3

UniXNU-fairlady-run59-timezone-parent-boot.img
75,046,912 bytes
SHA256 ac90bd10c18b960b4f31ad99ccd3f4d3a97ddeddf9c169bff348ff5bb7c3b7cf
```

仅由用户在父目录手动临时启动：

```sh
fastboot boot UniXNU-fairlady-run59-timezone-parent-boot.img
```

不 flash、不写手机分区，保留旧镜像。若 panic，请拍完整 MESSAGE 和 RAM DATA；
目录初始化成功预期 `dirs=0x20`，其余仍应 `stage=4 status=0 RO=0 ready=1`。
若仍然 tzinit/status=2，应继续收集真实失败路径，不扩大目录猜测或伪装退出成功。
若出现新的进程/错误，以原始信息为下一停止点；当前不宣称已解决 tzinit、vnode 或进入 UI。

## 发布后实机：2026-10-26 22:46

照片 `2026-10-26-22-46-34-414.jpg` 显示目录数确为 `0x20`，
Data 仍 `stage=4 status=0 RO=0 ready=1 bytes=0x2000000`，
RAM 写请求增加至 `0x7f`、failures=0；keybagd 仍选择 ephemeral 分支。
这次没有再停在 tzinit/status=2，新的首个 fatal 为：

```text
watchdogd[106] exited -- exit reason namespace 2 subcode 0x5 description: none
```

已核对本轮源码：namespace 2 是 OS_REASON_SIGNAL，5 是 SIGTRAP。
这是关键用户态进程退出后内核按原策略 panic，不是已证明的硬件 watchdog 超时。
照片没有用户态 PC/栈或断言文本，不能仅凭 daemon 名称判断具体缺哪个服务。
原 tzinit 的退出完成/状态码仍没有被直接采集，不把“越过旧停止点”写成直接退出证据。

root stage age=`0x48` 即 72 秒；`setconf returned` 和 `exec process signature accepted`
是保留的历史检查点，不是 watchdogd 的具体故障指令。内存 available=`0x92b0`
高于 critical=`0x3332`，UFS failures=0、签名 ready=`0x2b`。
发布时的 hardware_tested=false 报告保留不变，以上为后续观察。
[Run 60](run60-watchdog-trace.md) 优化同步绘屏开销并抓取原始用户态断点，不禁用 watchdogd。
