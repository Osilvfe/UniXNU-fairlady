# Run 67：FDR 客户端之后，核对 UI 进程

## 最新照片

`/home/osilvfe/Downloads/2026-10-27-17-29-55-066.jpg` 确认 RUN66，可读字段为：

```text
alive=6d pages=53b3
DISPLAY s=10 open=1/1 rc=0 copy=…
UC IOMFB_FDR_[89] t=0 F=1/0
M=0/0 s=0 p=0 rc=NA V=0/0 v=0
```

copy 后半段被反光遮挡，不将其抄成已确认的零或失败。
backend、原始 factory 与 common open 都已返回成功，但打开者显示的前缀对应独立的
`/usr/bin/IOMFB_FDR_Loader`。原始程序导入 FDR 与 IOMobileFramebuffer 库，涉及校准数据；
不能把它当成 backboardd 已打开显示或系统合成器已工作。
当前没有 validate、vsync 通知或首帧证据；M=0 仅说明旧观察点没有命中。

从真实 20H392 根盘只读提取 backboardd、FDR Loader 和原始 backboardd plist：
plist 为 `RunAtLoad=true`、`KeepAlive=true`、`UserName=mobile`，没有改写该任务。
这证明原始配置要求启动，不证明 launchd 已加载或进程已活着。
实际 backboardd SHA 为 `7aa6f8bf5ea2c3634fb8c8916a4e9c3c84508de78eccf57ca65c1ae4f676267c`，
不能套用 controller 中针对另一固定 SHA 的 haptic 等待脚本或断言本机卡在 haptic。
照片和原始输入哈希见 `out/run67-analysis/run66-hardware-observation.json`；
原始 Apple 文件只留在本地分析目录，不放入源码归档。

## 本轮源码定位

1. **补齐观测范围**：新增 `native-legacy-z-rpc-trace.patch`，仍由默认关闭的
   `XNU_NATIVE_LEGACY_TRACE` 门控。在三个 common method 分发点，记录 filter 返回后、
   callExternalMethod 前的原结果。因此可以看见过滤拒绝，而不把它伪造成成功。
   仍不覆盖 MIG 检查、参数验证早退、IOConnect trap 或所有 IOKit RPC。
2. **校准客户端过滤**：除真实 provider 外，按最近八个原始 factory 成功客户端的唯一
   registry ID 识别。没有原始 vptr 替换、client retain 或对象地址复用误判；该 ID 表有界，
   不保证保留超过八次重开后的全部历史客户端。
3. **隔离 UI 进程采样**：新增 `drivers/Display/UiProcessProbe.c`，参考 sheng
   `08cde20edc3254ed6f7df8d0f5384fb887786e8f` 的独立 worker、非阻塞发布设计。
   不直接复制其 raw proc_task 遍历方式：按当前 XNU 的私有 API，在 proc_lock 下取得一个
   BSD thread 并加引用，释放 proc_lock 后再用 scheduler/task try-lock 采样。
   只有等待且非 runnable 的线程才复制保存的 EL0 PC/LR/x16；不挂起、不改寄存器。
4. **明确读取边界**：采集时保留 VM map 引用；proc_iterate 返回、所有临时 proc 引用释放
   后，才对每个选中进程最多读取 16+8 字节的 dyld 信息，取得表中首项的加载地址。
   首项通常为主程序，但本轮没有额外读取 Mach-O header 验证 MH_EXECUTE。
   地址、数组 count 和 API 返回值均检查；失败显示零/不可用，不伪造地址。
   同名多实例每次只选第一个，避免覆盖已持有的 map 引用。
5. **不让诊断阻塞显示**：只在独立 kernel thread 每五秒捕获四个目标。proc 遍历、proc_lock
   或用户页读取仍可能等待，但不会在 heartbeat、绘屏锁、IRQ 关闭区或 panic 路径执行。
   绘屏只取已完整发布的非阻塞快照；没有每 exec 绘屏或逐事件打印。

没有绕过原权限/签名/根盘校验，没有禁用原始 watchdogd/launchd，没有伪造 swap、completion
或无条件 vsync。RAM-only Data、原始 Apple 图形组件、GOP CPU 后端不变，GPU 仍未启用。
这仍是定位版，不是已修复首帧的版本。

## 屏幕阅读

原 DISPLAY、UC、M/N 三行定义不变。ROOT 保留；其下增加固定 UI 状态区：

- `UI pass/seen`：完整快照次数 / 本次找到的目标数；pass=0 时尚无完成的快照，不能判断
  进程缺席。`w=0` 为空闲，1 为遍历，2 为进程锁/取线程引用，3 为线程采样，4 为镜像信息读取，
  5 为 worker 创建失败。冒号后的 BB/SB/LD/FD 是当前或最后操作的目标。
- `RPC=次数/状态`：上述三个 filter 决策观察点的次数 / 最近结果。NA 是尚未记录；
  非零错误不会被屏蔽。RPC=0 依然不能证明完全没有请求。
- `BB`、`SB`、`LD`、`FD`：分别是 backboardd、SpringBoard、launchd、IOMFB_FDR_Loader。
  每个目标两行，`p` 为 PID，`s=状态位/是否取得 scheduler 样本`，pc/lr 为保存的用户地址。
  这是当前第一个 BSD thread，不保证始终是 UI/render thread，也不是完整线程栈。
- `b` 为 dyld 首项加载地址，使用前应与原始程序映射核对；`+` 为 shared-cache slide，
  `t` 为保存的 x16，`C` 为 kernel continuation。
  只有结合状态才可解释；PC=0 也可能因为线程 runnable、锁忙或采样不可用，不代表没执行。
  b=0 可能是 dyld 元数据不可读；不能拿零做地址归一化。
- `absent in completed pass` 只表示该次没有找到名字，不表示从未启动，短命/重启过程
  可能被五秒采样错过。pass 长期不变、w 非零时先考虑采样 worker 阻塞，不把旧快照当新结果。

正常 UI 区只在内容改变时重绘；小于 25 行的 framebuffer 不显示扩展区。
panic 只加入 UI header、BB/SB 四行，当前现场重放共 30 行；两种屏幕宽度均不截断。

## 构建、主机检查与产物

独立 `out/run67-build` 从固定 XNU feed 开始，没有复用旧 kernel object。
仍使用用户目录 Linux 工具链、Run 65 的显示 ABI reference、已有 owner 签名材料及 26 个
原始预链接组件；原始组件可执行段哈希全部不变，五项资格仍为 false。
准确构建输入和命令见 `out/run67-analysis`；controller 与 XNU 源码增量和当前源码归档
在 `patches/run67`，不包含 owner keys、Apple 程序或磁盘镜像。

18 条主机检查通过，包括实际 dispatch/filter 片段的启用/关闭负控、ID 过滤、错误/输出
不变、原始 renderer、复制失败归还、panic 冻结、有界 swap、UI 引用/锁顺序、只读失败、
重复名字不泄漏引用，以及遍历被故意阻塞时快照仍不等待。测试的内核 API 为 stand-in，
不冒充实机执行；另已完成真实 ARM64/iOS17 `-Werror` 编译与完整内核链接。
最终封装回读、FAT/APFS 只读检查、固定 RELEASE loader 的实际 ADT parser 和原生 4K
签名/PAN 特征检查通过。相对 Run 66 只有 FAT kernel 改变；全部 boot args、配置、正确
Run 36 Shim/UEFI/DTB/signature、ADT、原始 trust 与 RAM Data 种子均不变。

```text
UniXNU-fairlady-run67-ui-state-boot.img
75,857,920 bytes
SHA256 6ed467bb49fbdbde92e869191dc499129c7ffbaeb9cc0963c7721ef7257e4889
source kernel eff509681603fad24b785db9d8a5519390ae9fd661b49b17b2f37119acb284b3
prelinked     84cc1cd0806c2ec17d4ec40a3cf77e9f8766ebd7865d4890c90c4bfabdb4d006
```

临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run67-ui-state-boot.img
```

确认 RUN67，等待 UI pass 至少两次，拍到 DISPLAY/UC/M、UI、BB/SB 两组状态；最好同时
包含 LD/FD。下一步按实际进程存在性、PC/基址和过滤结果定位，而不是继续猜复制错误。

## 后续实测（Run 68 工作时补记）

用户提供 18:13 至 18:15 的五张 RUN67 整屏照片。BB 后期出现，SB 名字对应的 PID 多次变化；
这提示进程更替，但还不能排除 fork 继承名字，不能直接等同于 crash。
LD 一次显示 211，是按名字选择第一个实例的探针缺陷，PID 1 并未因此被证明退出。
当前 XNU 的 `s=9` 为 WAIT|UNINT，`s=4` 为 RUN；后者的 pc=0 是探针主动不读 runnable
线程寄存器的结果。FD absent 与顶部最近历史 open 仍为 FDR[89] 不矛盾。

真实 20H392 cache、匹配 UUID 的解压 local symbols 与反汇编对照，将 BB 的采样 PC 归一到
dyld ObjC fixups 代码；这是等待时保存的用户 PC，不是异常记录。LD PID 1 则采到 workqueue
等待，不能当成整个 launchd 卡死。内存下降值得关注，但未取得 jetsam/退出原因。
末两张仅间隔四秒，字段相同不足以证明内核停机。详见 [Run 68](run68-ui-exit.md)。
