# Run201：Vulkan device 原始失败信息与寄存器回写边界

Run200 正确照片为 M=6501／E=6501、op18/0、q0/0。不是 memfail；最后 Note 成功不等于 Turnip device 成功。本轮不猜测硬件电源／SMMU问题，也不宣称修复尚未获知的 Vulkan 错误。

在真正的 Metal runtime 前以 RTLD_NOW 打开同一已签名 Turnip 库并核对 vkGetInstanceProcAddr；失败时保留 dlerror，否则保留 nmb_selftest 的真实错误。受保护 RAM Data 中固定96字节报告，经原同卷／root／0600／长度／NOFOLLOW及新增ASCII／NUL检查后一次性发布，**GPUE替换旧GMUM一行**，GPUR保留阶段／状态／提交统计，仍为六行、80列，不滚屏。失败后的错误采集不依赖重新打开 Native client。

同时修复 CP_REG_TO_MEM 固定验证4096字节的缺陷：按真实 CNT、零计数及64位成对语义检查完整目标写入范围，拒绝读寄存器越界／RO目标；仅增加已用于 NativeTimestamp 的0x8e7–0x8e8计数器只读范围，不放宽低寄存器写入。主机覆盖4095/4096 dword、短目标、RO和越界拒绝。

保留Run200压缩校验表／NativeUfs档案原字节、原RSA／逐块认证、128MiB UEFI上限、根盘／触控／panic／物理写入OFF。`python patches/run201/build.py`、`audit.py`、`audit-packed.py`、`snapshot.py`。

测试镜像`artifacts/current/run201/UniXNU-fairlady-run201-turnip-metal-boot.img`，只换boot。若失败请拍完整GPUE＋GPUR两行；成功仍要求M650f／E0／b0／q=N/N且N>0。构建与主机回归不是实机Metal渲染资格。
