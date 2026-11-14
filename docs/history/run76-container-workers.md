# Run 76：容器后台线程与原版监听对象

## 为什么换观察点

[Run 75 实机](run75-service-state.md#run-75-实机补记2026-10-28)确认 CM、UM 主线程均在
`CFRunLoopRun → CFRunLoopServiceMachPort → mach_msg2_trap` 等消息。
这不是可用 XPC 服务的证明，也未定位到等待初始化的后台线程。
容器错误仍为 51，继续显示三组主线程无助于分辨此问题。
本轮保持源码只读诊断，不继续猜目录，不修改错误返回或关闭服务。

沿用 Run 75 已核查的官方主仓 `120067c`、sheng `08cde20`、
13T `e1436a2` 及其框架 fork `c8a9ef3`；此前未找到适配本机 20H392 的直接修复。
本轮没有引入这些参考设备的地址、用户态兼容改写或服务禁用策略。

## 12 行面板

正常面板仍为九行观察和三行 BB/SB/MCM 退出、错误记录：

- CM：原容器进程身份、主程序基址和 cache slide；`L` 监听对象状态；已知主线程 PC/LR/trap。
- C1/C2：同一容器进程中前两个符合采样条件的后台线程；并非两个新的进程。
  排除主线程、runnable 线程、未取得用户态等待寄存器者，以及 syscall 368 的 workq 停车线程。
  最多读八帧，`B0..B4` 行显示本次最后四个返回地址，PC/LR 另行保留。
- 原 BB/SB 首错仍在 RAM 中，panic 时恢复原故障详情；保持既有冻结和首错策略。

每五秒在 task 锁下最多遍历 16 个线程，取得引用后释放 task 锁，
再用 IRQ 关闭的 thread sched try-lock 采集等待状态，恢复 IRQ 后释放引用。
task 锁不与 thread sched 锁嵌套。用户内存读取仍在所有遍历回调和 proc/thread/task 锁之外。
线程和 map 引用成对释放；每条栈仍限制对齐、递增帧链及 1 MiB 范围。
线程选择是有界的，不保证包含所有初始化线程；C1/C2 也不是稳定的 thread ID。
`threads=16` 时可能达到遍历上限，不能解释成该进程恰好只有 16 个线程。

## L 行的含义与边界

仅在准确匹配 20H392 cache UUID 后读取四个固定的原版全局指针槽，**不解引用对象**：

| 地址（未加 slide） | 原始 local symbol |
| --- | --- |
| `0x1e282dd48` | `__containermanagerd_start_xpc.userListener` |
| `0x1e282dda0` | `__containermanagerd_start_xpc.systemListener` |
| `0x1de6341a8` | `__containermanagerd_start_xpc_with_permanent_error.userListener` |
| `0x1de6341a0` | `__containermanagerd_start_xpc_with_permanent_error.systemListener` |

`normal`、`permanent` 为十六进制非空对象位图：bit 0=user、bit 1=system。
它们只表明原程序存放了相应监听对象，**不是端口注册、resume 或消息处理成功证明**。
只有 `e=0` 才接受这些值；1=无 map 或 UUID 读取失败，2=UUID 不符，3=指针槽读取失败。
全部槽读成功后才发布位图，不会将部分读取误当作完整结果。
原始符号和等待指令已由 `out/run76-analysis/symbolicate.py` 离线核对。

## 构建与测试

同 Run 75，只源码编译控制台、Entry.S、UiProcessProbe，替换独立显示归档中的实际成员，
完整重链接内核；Run 74 的 SVC 观察对象、Run 73 的目录初始化对象及其他输入均保留。
没有新 XNU 补丁、用户态修改或 Mach-O 二进制修补。

```sh
python out/run76-analysis/build-source.py
python out/run76-analysis/build-image.py
python out/run76-analysis/verify-container.py
python out/run76-analysis/symbolicate.py
```

通过的针对性检查：

- 实际服务探针 ASan/UBSan：引用/锁、IRQ、无回调内用户读取、原寄存器不改、
  16 线程预算、workq 停车排除、两个后台槽、八帧预算、深层四地址格式、UUID 不符和读取失败负控。
- container-call、ui-fault 与真实 framebuffer/panic 布局、首错冻结；
  1216×2640 和 960×1920 布局检查通过。
- 源内核及最终预链接均执行实际 ARM64 物理入口对齐检查，无早期未对齐访问。
- 独立回读确认相对 Run 75 只改变 FAT 内 kernel；Run 36 正确 Shim/UEFI/DTB/signature、
  ADT、全部参数、原始 trust、32 MiB RAM Data 种子和 512 MiB owned window 不变。

## 产物与下一步

```text
UniXNU-fairlady-run76-container-workers-boot.img
75,857,920 bytes
SHA256 5cc77050b401e66c177cdda3bbdf739c4394be329d0095255c61c2a6671a717f
source kernel a750f819477f87a2d3108e8f0ec5f3930e006b36eb46b50c3197cfbbca8bf758
prelinked     14f21991c322f87fa2162b5a1f49f3419108baf1e58f4079a0cac2bea6facf46
```

本轮尚未实机验证，不声称已修复容器。未连接或操作手机，未写入任何手机分区。
父目录执行临时启动：

```sh
fastboot boot UniXNU-fairlady-run76-container-workers-boot.img
```

约 30 秒后拍含 `L`、C1、C2 和 MCM 的完整面板；变化时隔十秒再拍一张即可。
由监听对象模式和后台栈判断初始化未完成、原程序永久错误路径或连接注册/处理问题，
再定位原始具体函数；不能用 `normal` 非零替代 XPC 请求成功证据。

## Run 76 实机补记：2026-10-28

照片 `2026-10-28-12-10-34-180.jpg`，SHA256
`38ac197e9115817fbd0e5e78791d6f2953d63f88c51ef7252f6c722821da7a87`：

```text
CM p=64/1 u=0 s=1/1 b=1003d4000 +=24838000
L normal=1 permanent=0 e=0 threads=3 pass=11
main pc=1e6e49030 lr=1e6e5ab18 t=-47
C1 absent; C2 absent
MCM p=56 error=51 at=1b25d6a08 CM p=64
```

UUID 与四个槽均读取成功，普通 userListener 指针非空，永久错误监听指针为空。
这说明普通监听对象已经创建，**不证明 bootstrap 注册或请求处理成功**。
本次遍历三线程，未触及 16 线程上限；C1/C2 未采到符合条件的线程，
不能当作没有后台线程或从未初始化的证据。
减去 `0x24838000` 后主线程 PC 仍为 `0x1c2611030`，MCM 调用点仍为
`0x18dd9ea08`；原错误未解除，未见新 panic 或 UI 首帧证据。

用户指出前置条件可能遗漏后，复查实际 ADT 确认根 model 仍为 OnePlus 15T，
缺少 target-type；旧“iphone_identity”实际只补了安全状态字段，不能称为完整用户态身份。
下一轮先源码修正身份，并审计 Data，而非继续增加探针。
见 [Run 77](run77-ios-identity.md)。
