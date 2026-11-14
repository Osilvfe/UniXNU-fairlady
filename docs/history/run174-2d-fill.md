# Run174：A840v2 A2D离屏填充候选

19:35实测失败：alive45秒，`GPU2D s=34/151 n=0/4 f=0 px=0 ok=0 p=1`。
复查固定固件0x8de4入口，0x8df0明确比较请求长度32，超过返回3；本版46词RAW违反协议上限。
HUD未显示细分传输返回，不能把151直接当作像素引擎故障；Run175据此在PM4完整包边界拆成30和17词，保留本版原源码/镜像。

2026-11-06。Run173照片确认256次串行设备写回及整页验收通过，alive=31秒。
本版缩短重复自检到8次，直接推进真实像素引擎，不增加滚屏或重复旧启动试错。

## 镜像与目标

`artifacts/current/run174/UniXNU-fairlady-run174-2d-fill-boot.img`

90,546,176字节；SHA256：`08e8fa639d025a939de7185a05dd77fdf73e837dfee6ac1558aaa1b011e78395`。

只换boot，根盘不动。目标`GPU2D s=36/0 n=4/4 f=47320004 px=ff20c0e0 ok=1 p=0`且后续alive继续增长。
中途s34/35、n0至3正常；GMUC/GPUF仍优先显示。错误150为准入，151为RAW/ACK，152为idle，153为像素/完成戳超时，
154为像素/记录/保护区损坏，155为健康检查，156为初始页非零。不要以屏幕是否出现色块作为本轮判断。

## 实现

沿用Run173已通过的HWSCHED控制权与闭合白名单，不引入AP ring或任意用户命令。
复用从未交给AP ring执行的既有8KiB缓冲：首4KiB为1024像素的R32_UINT单行目标，后4KiB保持零作保护区。
既有memptrs页的四个独立槽保存CACHE_CLEAN设备完成戳；其余槽及原CP写回页必须维持完整。
目标页、页表和权限早已在CP启动前冻结/验收，不需要新增物理页、动态映射或SMMU修改。

四轮不同颜色，每轮必须通过RAW ACK、idle、1024像素精确值、原有记录与全保护区验收，才能复用目标。
CPU不填充目标，不写非零完成值；下一轮不能靠上一轮残留值通过。全轮结束后停止命令，继续健康与完整性检查。
46词流只允许固定寄存器、格式、目标和本轮颜色/完成地址：BR同步与保留并发分箱关闭、CCU清理/失效、
R32_UINT A2D BLIT、CCU清理、CACHE_CLEAN带设备完成戳、同步恢复BOTH。
RAW/idle/完成均有界，单飞锁、不可变首错及在途故障不复位GMU保留；phase34/35不触发同步屏幕重绘。

## 匹配A840，而非照搬A830

13T参考`A830SelfTest::blitWords`与`NativeAdrenoRing::emitFence`提供A8xx 2D流和CACHE_CLEAN完成语义；
其A830/12MiB GMEM CCU常量不能用于本板。

本轮联网固定Mesa镜像提交`dcc51bad2014f2ed48be75333cd9480f18e8e592`：
<https://github.com/chaotic-cx/mesa-mirror/tree/dcc51bad2014f2ed48be75333cd9480f18e8e592/src/freedreno>。
`freedreno_devices.py`匹配A840 gen2、3 slice、6 CCU，sysmem深度192KiB/CCU（3/4）、颜色128KiB/CCU，
加上每CCU VPC位置/属性保留区，按`fd6_gmem_cache.h`从本板18MiB GMEM末尾计算：
depth=0xed0000，color=0xff0000；同版XML规定深度3/4编码为3，故`RB_CCU_CACHE_CNTL=0xced00ff0`。
API要求已通过的GMU上下文count=3、gmemKiB=18432，不符则拒绝。
同版`a6xx.xml`/`adreno_pm4.xml`及`tu_clear_blit.cc`核对寄存器、R32_UINT与事件/BLIT路径。
下载原字节及哈希保存在`out/current/run174/reference/`和测试报告，并随源码归档；不执行下载的Mesa脚本。

## 必要验证与边界

- ASan/UBSan执行实际串行/2D API、RAW、idle和隔离函数，模拟固件解析真实PM4并做四轮填充、4096像素与完成记录校验。
- 覆盖旧/缺失/错误像素、错误/缺失完成戳、全页保护区、ACK/idle/健康/CM3错误、重入、无在途复位、首错保持及完成后损坏。
- 46词白名单逐字段变异拒绝；Type4奇偶与实际PM4库比对，当前头重编原CP启动顺序测试；独立验证Mesa模型/CCU计算和九个寄存器偏移。
- 不重复运行未修改的安全/电源/页表历史整套回归；保留其Run173哈希和既有33种安全后端报告，明确不是本轮重跑。
- 五个生产对象仍实际重编，全重链；独立拆包核对正确Run36 header/shim/UEFI/DTB/signature，根盘配对配置和用户态不变。

保持4GiB/1GiB RAM Data、cpus1/init208、原CPU显示/触控/panic、六行HUD及物理写入OFF。
本轮未操作手机、ADB或刷写；测试结果是模拟固件，不冒充本机GPU结果。
这只是静态映射下的离屏2D候选，不在屏幕画色块，也不是动态BO/VM、Turnip/Metal/IOSurface或Hello加速已完成。
