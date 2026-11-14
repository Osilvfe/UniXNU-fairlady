# Run177：用户态二维 GPU 接入与自动验收

21:15 实测照片到 alive9 秒：`GPUUSR s=1/0 c=0 n=0/0 ok=0 p=0 e=0 job=5/0 add=3/0`。
GPU 服务就绪、三个 RAM 文件和 daemon union 验证通过，尚无用户连接；用户随后明确确认计数不会变化，具体观察时长未提供。
后续核对发现两项遗漏：探针 IOKit 引用应使用目标缓存的 `Versions/A/IOKit`；13T同版记录明确指出系统LaunchDaemons union不能改变签名缓存内的任务。
Run178修正依赖、补实际缓存任务入口及RAM阶段读回。目录可见不能等同进程运行；以下保留Run177发布时实现，不要求继续等待此版。

2026-11-06。继承 Run176 已实测的动态 BO、同 IOVA 换页、双 context 同步及回收。
一次推进实际 IOKit 服务、用户态程序、BO/完成/回读接口、自动启动和签名信任链；不是只加新探针或注册表身份。

## 已实现

`FairladyGpu2D` 挂在资源服务下，不干扰 display-subsystem 的 CPU 显示枚举。
`FairladyGpu2DClient` 只允许管理员、type0、原拥有 task 和单一连接；所有 IPC 输入大小、保留位、方法及描述符类型均检查。
新 ABI 是明确受限的 bring-up 协议，不修改上游 `NativeAdrenoABI.h`，不宣称可直接连接 Turnip/Metal。

| 操作 | 实际行为 |
| --- | --- |
| Query | 仅声明 32×32 R32_UINT 填充及回读，不声明 3D 或 IOSurface |
| Alloc | 从已有 NC 物理池分配自有 16KiB BO，最多四个，单调句柄 |
| Fill | 自动撤/换同 IOVA 映射，持有在途引用，封闭 PM4 30/17 词提交与 CACHE_CLEAN 完成戳 |
| Read | 实际设备完成后核对整页/保护区，经 IPC 复制 4096 字节到用户进程，不导出内核/物理地址 |
| Free | 完成后撤映射、双 context 同步，再归还对象池 |
| Finish | 确认本连接八次绘制、八次不同完成戳回读且对象已释放，接收用户验收 |

每次填充有独立单调设备戳 `0x47330000 | sequence`，不依赖旧四种测试颜色。
命令仍由内核构造并逐词比较，RAW 长度固定 30/17，用户不能提交任意 PM4、IB 或选择 GPU 地址。
无 CPU BO 映射，故不引入“释放 BO 后旧用户映射仍指向复用页”的别名漏洞。
丢 ACK、完成超时或上下文不确定时保留页/引用/映射，拒绝后续工作；不重置 CM3 冒充任务完成。

### 轮询与生命周期

原自检 worker 在用户接管后不再复制再写回 `gmu_boot`，否则会覆盖用户提交中新增长的 sequence/ACK。
实际 HFI 操作、映射、用户调用和后台轮询共享原 submitBusy 单飞锁；后台遇忙只跳过本次，不报告硬件故障。
每个连接另有 IOLock，串行处理 externalMethod/close/stop；关闭时只能回收确定完成的对象，异常时隔离而非释放。

## 自动用户程序与信任

构建真实 ARM64 subtype0、iOS17 Mach-O `fgpu-probe`，仅依赖目标 libSystem 与 IOKit 的公开 C 调用，不需要 Foundation。
Linux 本地编译 Procursus ldid，固定 `af86971ae72ec3ed3d0a699107c4e882324c941b`；不把兼容 codesign 空脚本当签名工具。
逐页重新计算签名 SHA256，验证 CodeDirectory 的 4KiB 页、所有代码槽、XML/DER 特殊槽及真实签入的授权：
`com.apple.private.security.no-container` 与仅命名 `FairladyGpu2DClient` 的 IOKit 类授权。
仅为该确切 CDHash 增加一个 owner trust module；原 21H461 两个 Apple module 原样保留，签名和根盘校验没有关闭。

使用已有 `native_gpu_addon_install` 压缩文件协议与 RAM Data 只读 union job mount；不替换整份 kern_exec.c。
为保持正确 Run36 UEFI、不依赖旧 loader 是否支持 `.gpuaddon`，RamBlock accessor 优先取得内核内嵌只读 addon，
没有内嵌数据时仍保留原 ADT 路径。RamBlock 源码仅增加弱入口声明及优先分支，其他内容逐字节对照。
boot 配置只增加 `sheng-gpu-addon=1`；ADT、Data seed、Root/SystemOS、CPU 显示/触控和物理写入 OFF 不变。

三个 RAM 文件：`/private/var/ngpu/bin/fgpu-probe`、`daemons/org.blu-sharky.adrenoprobed.plist` 和 `daemons/com.apple.bluetoothd.plist`。
后者借用上游记录的未适配 Bluetooth RunAtLoad 名称，避免 union 目录枚举遗漏新名称；不动根盘原 job。
独占、NOFOLLOW、root0600 的 RAM marker 保证两个 job 最多执行一次测试。不存在持久化改写，重启即清除。
没有安装 Metal bundle，因此 Extensions addon source 缺失不作为本版失败，重点看 daemon 的 `job=5/0`。

用户程序等待服务、查询 ABI、分配两个不同句柄，以八种不同颜色交替填充；逐次比较设备戳并在用户空间校验 1024 个像素，
共 8192 次结果比较，再释放两个 BO、提交 Finish、关闭连接。
它不是内核直接调用 externalMethod 假装用户态；模拟测试在主机运行同一 C 程序，实机将在独立 launchd 子进程执行。
RAM 诊断文件：`/private/var/ngpu/fgpu-report.txt`，stage11/status0 为用户程序最后关闭完成；签名/打开等失败也记录阶段及错误。

## 验收与边界

镜像：`artifacts/current/run177/UniXNU-fairlady-run177-user-2d-boot.img`。
SHA256：`1adddedd421c242a28d9489d9f68d30df8c334896eb9475b36a88d7afcb3ea1b`；90,578,944 字节。
只换 boot，21H461 根盘与 unixnu 分区不动。Run176 实测基线和原源码/镜像/归档均保留。

末行预期：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 job=5/0 add=3/0`。

- `s`：1就绪、2连接、3分配、4完成绘制、5用户验收；斜线后是 IOReturn。
- `c`：成功打开连接次数；`n`：本连接完成绘制/不同设备戳回读次数。
- `ok`：用户验收数；`p`：隔离；`e`：内部详细错误，160至165为填充准入/RAW/idle/完成/静态记录/健康，180至195沿用 VM。
- `job=5/0`：daemon 只读 union 同时能看到原 backboardd job 和自己的 job；不单独证明进程已运行。
- `add=3/0`：三个 owner 文件成功处理且安装无错误；也不单独证明执行成功。

不要求屏幕出现色块：本版离屏结果送到真实用户进程，而不是 GOP/IOSurface，因此 Hello 仍是原 CPU 链。
`c=0` 优先排查任务启动/签名/IOKit 授权；`c>0 n=0` 看准入；计数中途失败看 `e`、GPUF/GMUC 首错。
如失败只需最后完整 HUD 和是否 900e，无需重测 Run176，也不采集加密 dump。

本地：同一用户 C 程序通过 mock IOKit 编组进入实际桥接器、BO/VM、RAW/HFI/PM4 实现，
完成八轮交替填色与用户像素验证；ASan/UBSan 覆盖 busy 轮询、恶意尺寸/句柄/保留位、正常关闭回收、丢 ACK 后引用和页保留/不复位。
原 VM/PM4/固件32词边界回归保留。真实重链、4KiB签名、Apple trust module 不变和正确 Run36 拆包单独验证。
主机模拟不是实机 IOKit、AMFI 或 DMA 证据；发布时尚待实机，未宣称长期稳定。

本版还没有 shader/3D、NativeAdreno Turnip ABI、Metal 插件、IOSurface 导入或系统 GPU 呈现；这些不会通过伪注册表属性提前宣称。
