# Run192：资源/VM阶段——多资源驻留、大BO与CPU映射

## 后续实测：资源阶段通过

2026-11-08 12:35照片alive=0x48（72秒）：`L4/4 R12/12 g26/44/26 m2 a4 v20/6 ok1 p0 e0 u48/0`及四个左右双色块，四资源独立IOVA驻留、MB级BO/921页Surface、2个只读用户映射、交错绘制/全部同伴检查/释放关闭的合同通过。1025页上限仍仅主机资格；当时copy0/ffffffff、retire0，未捕获系统CPU交接，不据72秒照片认定显示回归或长期稳定。证据`patches/run192/hardware-20261108-1235.json`晚于原源码归档，原boot/冻结源码/归档保持。下一阶段推进真实纹理读取/Alpha分层合成，以下为原发布记录。

日期：2026-11-08。基线为Run191的实机可变布局闭环，不覆盖其boot、冻结源码或源码归档。本次只构建测试boot，不刷写手机或更改根盘/分区。

## 本阶段交付

- 将通用资源从单个复用IOVA推进到4个同时驻留的稳定独立地址；32MiB GPU下半区、4个8MiB槽、18页固定表图。每个对象按真实路径更新全部L3页、双context TLB同步并审计全图/空洞；原同IOVA A/B路径单独保留。
- 私有BO backing独立动态分配，不再与64KiB旧池争用。BO和Surface上限均为4198400字节/1025页，包含至少4KiB trailing guard；GPU fence仍在独立私有页，绝不映射给用户。
- 新增FGPU ABI10资源信息中的GPU地址及CPU_MAP/UNMAP接口。只对当前固定签名拥有者的私有BO创建只读、cache-inhibit映射，任务和权限由内核固定；不接受用户传入任务或缓存模式。Surface沿用原自有共享页，不二次导出。
- 程序绑定资源地址、保持不可变GPU命令；分段读回只做一次全量验收和各段cache维护/核对，避免每4KiB重扫整个MB资源。释放前要求显式WAIT且CPU映射已撤销；正常关闭自动收尾，未知DMA/完成失败保留资源、不复位重试。

## 一次性实测合同

两块BO：1024×256/pitch4096/1052672字节；512×512/pitch2112/offset256/1089536字节。两个真实IOSurface：512×384/pitch2048/790528字节；720×1280/pitch2944/3772416字节。4个资源、8个程序全部同时存活，正好占16个原命令槽。

各目标按0/1/0程序轮转，目标间交错提交；每次设备fence完成后直接读取所有4个资源的全部像素/prefix/行padding/trailing guard，核对同伴未被覆盖、GPU地址不漂移。BO通过真实只读用户映射读取，Surface通过原IOSurfaceLock读取；IPC分段边界和实际像素快照也保留。最大实际导入为921页；1025页上限由主机边界回归覆盖，发布时尚未取得硬件资格。

新12帧24IB，原8批20IB保留；累计26次GPU命令发布、44IB、26次释放、20次快照。每个测试图块为左右两色，四块颜色顺序轮换，替代Run191的2×2格；这些仍是实际GPU像素缩略图经CPU复制呈现。

成功HUD：`GPUUSR L=4/4 R=12/12 g=26/44/26 m=2 a=4 v=20/<正数> ok=1 p=0 e=0 u=48/0`。
L=资源创建/释放，R=render/WAIT，g=全部发布/IB/释放，m=BO映射累计数，a=同时驻留峰值。失败只需完整HUD/图案照片，保留e/z/u；u39–47为能力/资源/程序/render/WAIT/读回/呈现/释放，49/50/51为CPU映射/全同伴检查/撤销映射。只换boot，根盘和用户态不变。

## 本地验证与边界

生产路径ASan/UBSan测试包括真实签名探针C代码的IOKit/IOSurface框架模拟、PM4真实解释、四资源驻留及全部同伴检查、跨2MiB叶表/所有修改页发布、32MiB空洞审计、双context同步、非顺序释放和旧映射互斥。加入分配/prepare/物理范围/NC/map/complete失败、隔离保留、外来/陈旧/重复映射、close收尾与1025页全IPC读回的线性cache工作量测试。原panic/六行HUD/CPU交接/触控相关编译和UFS30秒期限、不重试、不放宽隔离的回归保持。

仍是单拥有者、同步有界2D资源后端，不是通用PM4/异步队列、NativeAdreno ABI2、匹配A840v2的Turnip、Metal/3D、零拷贝或Hello GPU合成；不注册空壳插件。后续系统用户态仍需实际命令/队列和shader驱动合同。本次不声称UFS故障或长期稳定已解决。

## 发布文件

镜像：`artifacts/current/run192/UniXNU-fairlady-run192-resource-vm-boot.img`。
编译/回归/拆包报告：`out/current/run192/analysis/`；源码/测试：`patches/run192/`。
源码归档：`out/current/run192/analysis/source-snapshot.tar.gz`，创建后逐字节回读校验，包含基线历史、编译源、报告与本轮文档。
Run36头/UEFI/shim/DTB/签名、4GiB/1GiB RAM Data、init208、CPU显示/触控/原panic、六行HUD和物理写入OFF不变。
镜像90,677,248字节，SHA256 `264b245098c6fd7775e659a093b623a182cd3683a750b70c0fcbca4fef4749fc`；sidecar与独立verification.json一致。
8个实际ARM64对象重编译并完整源码重链、ASan/UBSan回归、正确Run36封装核对通过；独立审计验证2143份编译源、61份冻结补丁、1025个复用链接输入及47个STR/DSB对，未改原Run191 boot/源码归档。上述为本地资格，手机硬件待测。
