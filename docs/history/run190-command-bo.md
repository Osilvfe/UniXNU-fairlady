# Run190：持久GPU命令子分配与直接IB取指

## 21:06实机结果

照片alive0x41（65秒）：`GPUUSR n=16/16 i=2/8 b=8/8 g=10/20/10 v=8/1 ok=1 p=0 e=0 u=21/0`，4/3/2/1条色带实际可见。
10份GPU可寻址命令子分配创建后，用户上传区实际覆盖；8批20个IB从持久地址取指、全部共享面分区像素/保护区、显式设备fence、CPU呈现与资源释放/关闭通过。`g`依次为实际GPU命令发布、完整验收IB、GPU命令释放数，不再使用Run189的q计数。

证据`patches/run190/hardware-20261107-2106.json`；原图备份`out/current/run190/analysis/run190-20261107-2106.jpg`，SHA256 `850acb1fb25bf54ec643c51b7d60062f89744c722657fd2c91f6de7b1cad4738`。
当时系统copy0/ffffffff、retire0，未捕获CPU显示交接；ffffffff仍为未记录结果的初值，不据65秒照片认定交接回归。交接后补绘、长期稳定和UFS故障解决仍未验收。

## 实测镜像

- `artifacts/current/run190/UniXNU-fairlady-run190-command-bo-boot.img`。
- 90,656,768字节，SHA256 `989314fcc011a097c4c3f3b94629bc219923d119d9a8e21049c412ddf2d7b561`。
- **只换boot**；根盘、分区及苹果用户态文件不变。正确Run36 UEFI/header/shim/DTB/signature/FAT拼接、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控/六行HUD/原panic和UFS30秒读期限保持。
- 不要求重跑同一探针。后续若出现故障，保留完整GPUUSR中的e/z/u；e230为持久命令页初始化或完整性，e220–225为批次前置/RAW/idle/fence/完整性/健康；u36创建、37批次、35等待、38释放。

## 相对Run189的实际推进

Run189的命令资源是CPU端副本，每批仍复制36词主体到ring第二页，并在设备完成后清空。Run190将其变为持久GPU可寻址的内核命令页子分配：创建时一次验证/重定位/发布，父流直接引用稳定GPU地址；批次之间既不重写主体，也不清空暂存区来伪装持久复用。可见图案相同，但取指与资源生命周期不同。

复用原0xf0000004、16KiB、0x305非特权GPU读写分配中、对齐ring之后的第三个4KiB页；原8KiB ring视图不扩大。显式要求原分配至少能容纳对齐后的12KiB，拒绝溢出或错误句柄/flags/权限；第三页原本已由相同的CB0/CB1图覆盖并接受逐页转换验证。无新SMMU映射、可执行权限、固件、安全窗口、SID/电源变动。

4KiB页划为16个256字节槽，每槽36词GPU主体加零padding；空槽全零。CPU保留不可变规范副本，完整核对所有槽的主体/padding/空槽；发布和释放使用原NC视图及全屏障。仅目标地址被固定重定位到现有串行VM槽；线程同步、WFI与最终完成fence仍位于15/19/23/27词父流。资源释放前必须成功显式WAIT；session与GPU槽双引用，旧代次、跨session内部存储和在途释放被拒绝。

未知DMA、缺ACK/fence/IB不返回或任何命令页破坏均保留引用和原共享页pin/映射，不重试/取消/复位。命令页在WAIT之前损坏也不能提前退休；close仅清理无引用资源，未显式wait仍保守拒绝。

FGPU ABI8新增persistent-commands能力，未改变既有线缆结构大小。它是固定大小、固定映射、受限2D的**持久GPU命令子分配**，不是通用尺寸GPU命令BO、任意PM4、多任务异步队列、NativeAdreno ABI2、Turnip/Metal/3D或Hello GPU加速；显示仍为GPU结果经CPU复制。

## 本地验证与归档

- 8个实际ARM64对象编译、完整ASan/UBSan实际C探针/生产UserPort/VM/RAW/PM4回归、真实重链/prelink及独立Run36拆包通过。
- 验证命令页创建后跨8批保持字节不变、20次直接持久地址取指、每个IB对独立分区的贡献及10份资源释放后全零；原单IB/私有BO与全部导入/cache/双TLB/panic/UFS回归保留。
- 逐个破坏命令页1024个字，覆盖主体/padding/空槽；另测原分配边界、错误长度/溢出、跨session隔离、引用中拒绝销毁、同GPU地址旧代次失效和WAIT前损坏保留资源。
- `python patches/run190/audit.py`检查实际MMIO STR→DSB不使用零寄存器、导入cache指令、源码与复用输入哈希，以及控制台除RUN标签外逐字节保持Run189原样。
- 镜像首次构建已被用户实测。后续只修正归档脚本路径；重复重链与实测原native仅8个N_OSO对象时间戳、共16字节不同，其余字节完全一致。保存两份对照，恢复原native及原boot，不修改任何二进制字节，不以重复构建替换实测基线。证据`analysis/tested-release-restoration.json`；恢复后重新独立拆包、源码/链接输入和指令审计通过。
- 构建入口`python patches/run190/build.py`拒绝覆盖已发布镜像；归档`python patches/run190/snapshot.py`同样拒绝覆盖。归档在本次实测后创建，包含实测证据；Run189原源码归档和实测发布物保持。

下一主线是通用资源尺寸/布局和匹配A840v2的真实用户态提交合同，再接系统渲染。持久取指通过不代表可以直接套用A830 AP ring或发布空壳AGX/Metal注册。
