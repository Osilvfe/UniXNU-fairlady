# Run178：从目录可见修正到真实用户程序启动

## 21:45至21:47实测更新

alive9秒尚未触发入口；alive0x2e（46秒）已到 `x=1/1 u=0/0 r=2 c=0 n=0/0`，后续CPU显示copy7/0时相同。
首次DumpPanic定向已触发，但exec_activate_image返回EPERM，尚未到用户连接或GPU调用。原x1未区分具体子阶段，不能直接指认MAC或launch约束。
随后出现panic；照片运动模糊，caller和实际原因无法可靠解码。用户要求等下次，不要求复现或密文dump。
本地另确认用户CodeDirectory.flags=0且无CMS，漏显式CS_ADHOC；Run179重签并补不可变首拒绝阶段。
还修正panic捕获只追加、不处理清行/光标回退造成旧占位文本残留的问题；这不是已知的原panic根因。
证据：`patches/run178/hardware-20261106-2145.json`。以下保留发布时说明；原boot、源码和原归档不回写。

2026-11-06。Run177用户确认 `c/n/ok` 不变，不再要求继续等待。保留Run175至177的源码、镜像和原始归档。

## 两项遗漏与上游依据

1. 目标21H461缓存的IOKit install name为 `/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit`，Run177引用了省略Versions/A的路径。
   本版构建时先验证缓存UUID/哈希和图像表，再使用精确名字链接；不能只凭名字不同认定其是唯一根因，文件别名仍可能存在。
2. Shad0w23333/UniXNU-OnePlus13T的Adreno830进展明确记录：21H461 launchd只从签名缓存读系统任务，系统LaunchDaemons union既不能新增也不能替换任务；它们也遇到adrenoprobed从未运行。
   参考固定提交 `8c1829588f75490093c74d42143305d292c26114`，`Adreno830/docs/PROGRESS.md` 的“21H461 的 launchd 正常开机”段。
   这是上一版自动运行设计的具体缺口；`job=5/0`验证的是目录可见，不能证明进程已启动。

## 实际入口与安全边界

沿用上游的首次DumpPanic缓存任务入口思路，不替换根盘或苹果用户态指令。
仅在 `fairlady-gpu=1 sheng-gpu-addon=1`、Data stage4/可写/root条件成立、调用者为root launchd/xpcproxy、请求路径精确为 `/usr/libexec/DumpPanic` 时尝试。
目标RAM文件必须存在、普通文件、root0755、尺寸匹配、与 `/private/var` 同挂载；缺失或条件不满足时维持原DumpPanic行为。
CAS限定每次开机只定向一次，并记录实际子进程PID。重新保存实际可执行路径，后续标准namei、权限、代码装载和签名链保持。
此操作借用一个非关键诊断任务，本次开机它不再执行原DumpPanic；内核panic显示路径保持，原根盘文件不修改。

上游另记录系统缓存任务携带SYSTEM_SERVICE启动类别，会拒绝Data上只有owner信任的程序。
本版不采用全局 `sheng-no-lc`：仅对已定向PID、有效CS_VALID/CS_SIGNED、真实vnode原路径/root0755/尺寸/同挂载、确切新CDHash全部匹配的探针，将该次spawn类别改为NONE。
哈希不符拒绝，不伪设签名/平台标志，不豁免其他程序；仍无条件走原MAC启动约束钩子和后续进程/线程签名处理。
仅替换原105版kern_exec中的小范围钩子，完整其余源码哈希固定；不导入其他机型的整份kern_exec。

## 直接读回用户阶段

GPU worker接管后，每秒在submitBusy锁外只读 `/private/var/ngpu/fgpu-report.txt`。
要求Data就绪、NOFOLLOW、同Data挂载、普通文件、root0600、精确36字节；核对固定前缀/分隔符/小写十六进制/换行和stage1至11。
所有已打开vnode在各错误分支关闭，lookup的Data vnode释放；短读、权限、格式和close错误不伪报成功。stage11/status0后停止读取。
不向屏幕热路径做文件I/O，不把用户报告作为内核DMA完成判据，不改六行HUD或开启物理写入。

末行：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 j=5/0 a=3/0`。

| 字段 | 含义 |
| --- | --- |
| c、n、ok、p、e | 原真实连接、绘制/回读、验收、隔离与内部错误 |
| u=阶段/状态 | RAM用户报告；1进入main，2服务等待失败，3打开服务，4查询，5分配，6填充，7回读，8像素，9释放，10Finish，11关闭完成 |
| r | 读取errno（十进制），0已读取；初值EAGAIN，2为尚无报告，不单独证明main从未运行 |
| x=阶段/errno | 0未定向，1激活结果，2确切签名/类别校验，3MAC启动约束，4最终进程/线程签名结果；后阶段覆盖前阶段，非零为失败 |
| j、a | 原任务union/文件安装状态，单独不能证明执行 |

成功需要真实连接和八轮设备绘制/用户像素回读、Finish、关闭报告共同到达，而非仅x4/0或目录存在。
失败只需最终完整HUD及是否900e，不要求重跑Run176或加密dump；`u=0/r2/x0`优先看缓存入口，`x4/0但u0`仍需分辨用户装载/报告写入，不能直接指认dyld。

## 构建与验收

镜像：`artifacts/current/run178/UniXNU-fairlady-run178-user-2d-boot.img`。
SHA256：`3a30a33725ae387af753c9f7ddba379eebd495b1a57168b2e035b959ece4b0c6`；90,583,040字节。
用户程序CDHash：`6ffd4f9053c07866113d9761b62f0d52a64ad918`，代码仍按真实4KiB SHA256槽和entitlement校验。
只换boot，原两个Apple信任模块逐字节保持，旧owner模块替换为新确切哈希，仍三个模块，不累加旧探针授权。
ADT、Data seed、配置、Root/SystemOS均保持；Run36 shim/UEFI/DTB/尾部签名、4GiB内存、1GiB RAM Data、init208、CPU显示/触控/panic、物理写入OFF保持。

定向host ASan/UBSan覆盖实际入口/签名类别/报告实现：一次性、错误调用者或模式/挂载拒绝、错误hash/签名位/路径拒绝、非目标PID无影响、读权限/短读/关闭/36处格式损坏、成功后停止读取。
保留实际用户C程序经mock IOKit进入真实runtime/BO/VM/RAW/PM4的八次填充与8192用户像素比较，以及已有VM/固件32词边界定向测试；不重跑无关旧自检。
真实C/C++对象重编、完整内核重链、预链接和独立正确Run36拆包核验；原文件哈希和链接输入单独留档。
主机模拟不是实机IOKit/AMFI/DMA证明；尚待实机，不宣称shader、3D、Turnip、Metal、IOSurface或Hello GPU加速已完成。

Run177原始归档SHA256为 `c3f6ed0b1fffc2f4a7d3a6d08b2b18ced4f8a20b425cfbd083e6701dd4d271bd`，保持不改。
归档生成后更正了活跃硬件证据JSON中的照片SHA及用户补充观测；本版收录更正后的JSON，旧归档不回写。
