# Run193：真实纹理读取与分层Alpha合成

测试boot已构建：90,685,440字节，SHA256 `8cb6b6acfc2b50b49d0678763c3069036b6631d66f022582a88e9cea75c06a89`。ASan/UBSan生产路径、独立纹理/混合模型、8对象源码重链/Run36拆包及47个STR/DSB核对通过；手机硬件待测。

在Run192四资源/MB级BO实测基线上推进GPU合成，而非重复填色测试。FGPU ABI11新增SOURCE_COMMIT/COMPOSE两个类型化方法：两张真实、非均匀IOSurface作为纹理，GPU在512×384输出BO中进行1–4层裁剪复制/预乘Alpha source-over。

- `GpuComposeWire.h`、`GpuResourceCore.h`：固定场景合同、同拥有者source句柄、全覆盖第一层、矩形/格式/溢出检查；不接收用户GPU地址或任意PM4。
- `GpuComposeSeq.h`：A8XX TPL1采样、UNORM8、RB_A2D_PIXEL_CNTL混合、53词不可变IB；每层独立GPU纹理读取，只有父流线程同步和最终设备fence，仍沿原HWSCHED/安全/电源路径。
- `GpuComposeMemory.h`：提交前后核对源面摘要/预乘条件/保护区、实际目标像素/行padding/guard/私有fence。CPU仅上传源图、验证结果和复制实际GPU快照，不绘制或混合输出。
- 显式WAIT前保留目标、全部去重源面、导入pin和命令引用；失败不reset、不释放未知DMA资源。输出仍依赖源面做验收，必须先释放输出再释放关联源面；正常close按此顺序清理。
- 真实C探针保留Run192闭环，再执行纯纹理复制、1/2/3层透明覆盖，包含Alpha 0/128/255、裁剪偏移、不同pitch、重叠和同源复用。目标通过只读NC用户映射逐像素核对；四个可见缩略图从纯底图逐步增加橙色透明叠层。
- 主机端执行真实RAW/IB/寄存器解析，独立浮点纹理/混合模型与整数参考比较；覆盖缺层/丢fence/ACK/不返回、源面变更和目标/命令/guard损坏，以及原GPU/VM/显示/panic/UFS回归。

成功：`C=4/4 L=7/7 g=36/54/36 v=24/<正数> m=3 a=4 ok=1 p=0 e=0 u=57/0`。C为合成/WAIT，g为全部GPU命令发布/IB/释放，v为真实像素快照/CPU绘制。失败保留完整e/z/u，u52分配、53源面commit、54合成、55WAIT、56读回/呈现、57释放关闭；e250–255对应合成安全检查/发包/空闲/设备fence/验收/健康。

构建`python patches/run193/build.py`，审计`audit.py`，归档`snapshot.py`。镜像`artifacts/current/run193/UniXNU-fairlady-run193-gpu-compose-boot.img`，只换boot，不改根盘/分区，不覆盖Run192实测boot/冻结源码/归档。正确Run36 UEFI、4GiB/1GiB RAM Data、CPU显示/触控、六行HUD、原panic、物理写入OFF和UFS30秒期限保持。

仍是固定功能GPU场景合成验证，不是backboardd/Hello已切换GPU。Metal→metal2vulkan→Turnip→NativeAdreno ABI2的系统路由尚未接入，不注册空壳加速器；扫描输出仍由CPU复制。见`docs/history/run193-gpu-compose.md`。硬件待测。
