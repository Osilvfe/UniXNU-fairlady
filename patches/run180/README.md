# Run180：原任务路径的只读执行视图与静态信任位置

Run179在alive0xce（206秒）仍 `x=12/1 c=0 u=0/0 r=2`，HUD copy0，用户报告没有显示交接。
实测已定位MAC vnode exec拒绝，尚无GPU用户调用。本地运行原版AMFI钩子的真实ARM64指令，五种非空flags参数均返回0；当前安全组合指向Sandbox，不再归咎于缺ad-hoc标志。

本版不改写执行路径到Data：在RAM准备 `exec/DumpPanic`，通过只读bindfs union显示在原 `/usr/libexec/DumpPanic`，保留同目录其余原文件。
只接管该诊断任务；原根盘字节不改，重启消失。只读视图、root0755、尺寸和完整SHA256通过后才跟踪该PID；实际CS_VALID/CS_SIGNED及确切CDHash通过后才纠正该次启动类别。
正常Sandbox/MAC/签名/启动约束仍执行，不加入全局放行，也不增加no-sandbox/platform/get-task-allow授权。

另修复Run177起owner模块抢占首静态槽、System模块后移的问题：slot0保留原2478条记录并只加1个探针哈希；slot1恢复原System模块76条；原Static完整模块另存slot2。
两个Apple原模块完整字节仍保留，所有原记录/标志不变，不额外信任其他代码。此为确定的加载语义修正，是否解释无显示仍待实机。

镜像：`artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img`。
90,640,384字节；SHA256：`bb7ee3ecdc40aafd5a093b6d23767139b45870d2ecffa12ba9c19fe55bf98fee`。
只换boot，根盘和unixnu分区不动；Run36 UEFI、4GiB/1GiB RAM Data、init208、CPU显示/触控、六行HUD与物理写入OFF保持，继承Run179 panic画布修复。
先看 `m=5/0 a=4/0`；成功重点仍是 `x=4/0 u=11/0 c=1 n=8/8 ok=1`。m是实际执行视图，不再显示无助于启动判断的j目录状态。
定向模拟/签名/真实源码重链/独立拆包通过；尚待实机，不是Turnip/Metal/3D或Hello GPU加速。详见 `docs/history/run180-user-2d.md`。
