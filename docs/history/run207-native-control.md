# Run207：从已通过的BO映射进入真实Turnip命令流

## Run206实测

照片2026-11-08-22-55-14-083.jpg清楚显示GPUR M6501/E0/b709b0002/op5/e00002c7/q0/0/r0/cm5/5/0/kg3。kg3确认原kobject回调确实拒绝map2863，精确owner授权命中；cm5/5/0确认五次标准IOKit映射完成且成功。Run205的0x35前置拒绝已越过，不再继续猜改CPU缓存/映射权限。原照片与逐项解读在patches/run207/hardware-run206-20261108-2255.json及analysis/hardware。

本次0x709b0002按实际Mesa生成头解为CP_BV_BR_COUNT_OPS，opcode0x1b、payload2。原gpuNativeOpcode缺少此包，gpuNativeSnapshot在向GPU发送之前拒绝，method5返回kIOReturnUnsupported。q0/0与此一致；E0不是终点，通过仍需M650f及完整像素验收。本图不能判定拍摄后是否继续运行。

## 一并补齐的下一阶段

固定实际编译Mesa的tu_cmd_buffer.cc、tu_cs.h、PM4 XML及生成头，检查命令起步的BV/BR offset设置后，紧接BR和BV的CP_SET_AMBLE。只放行1b会立刻在55再失败，而直接放55会留下可变的用户态命令指针。本轮把这些作为一个完整阶段处理：

- CP_BV_BR_COUNT_OPS只接受定义的1/3/4单词操作或2＋16位BR offset双词形式；未知位/错误长度拒绝。
- CP_SET_AMBLE只接受类型0/1/2、20位长度和合法对齐地址。类型3是可关闭保护执行的KMD amble，始终拒绝，包括空形式。保留位、空长度非零地址、非空零地址均拒绝。
- 非空amble按原IB/DrawState一样，从owner映射BO中递归复制/校验并重定位到私有快照，原8层/1MiB预算不变；不能直接保留可写源BO指针。坏跨度/循环/过量递归/嵌套受保护包仍拒绝。
- 同步支持接下来渲染路径已使用的零payload CCHE invalidate、3词tracked-reg写（已知tracker1/2/4及原0x2000..0xffff绘图寄存器范围）；不开放内核SMMU、protected模式、未知包或A650专用tracker。原thread-control只增加已知线程/flags的类型检查。

## amble与快照的生命周期

BR/BV可在同步/上下文切换时使用amble，不能只等一个BR fence便让快照覆盖/释放。本轮在私有根命令区追加固定21词尾：SYNC BOTH并禁用并发、WFI、禁用两线程draw-state、清类型0/1/2用户amble、同步回BR。原父流的私有fence在此之后才执行。原32词raw限制与19词HWSCHED封套不改，不能将35词直接塞进原32词raw数组。

发送前检查根IB引用均在已验证私有快照跨度内，并逐字核对清理尾；不完整尾禁止提交。清理完成前，arena和所有资源仍保留；超时/健康失败/未知DMA仍poison并保持引用，不重试、复位或放松隔离。原封套末尾的双线程同步保持。

## 本地验证与边界

新ASan/UBSan测试执行真实tu_init_hw尾段和tu7_thread_control/tu7_set_pred_mask，使用真实生成PM4常量，构造原0x709b0002及BR/BV amble，验证重定位、源BO改写不影响快照和各种坏输入拒绝。执行实际生产FairladyGpuNativeExecute的成功/失败/超时分支；测试模型检查双线程draw-state及三种amble先清理，再允许私有fence。模型不是手机固件行为的替代，实机仍待测。

原Surface/GPU/scanout/映射/签名/根盘回归继续运行。真实Turnip、probe、签名、两个自己的trust条目、addon与Run206逐字相同，不重编渲染器、不改内核GPU电源/PM4硬件初始化/SMMU路由。仅13个内核对象源码编译/重链，旧发布物保留。

## 测试

镜像100,229,120字节，SHA256为78e11ae2ef6ae0d95fce5f910c8456a12bed1263075d04e34473dc72b1bdacf3。预链接128,110,592字节，128MiB余量6,107,136字节；13对象源码编译/重链、原回归/新增ASan/UBSan及Run36封装/签名/指令/只读压缩策略审计通过。源码归档out/current/run207/analysis/source-snapshot.tar.gz，旧发布物不变。

只换boot，继续原21H461根盘：artifacts/current/run207/UniXNU-fairlady-run207-turnip-metal-boot.img。

拍完整GPUE＋GPUR即可，无需等待Hello。重点是b是否清零、op5是否仍拒绝、q是否从0/0前进；若遇到下一条明确拒绝，完整b/op可定位包或GPU阶段。最终仍须M650f/E0/b0/q=N/N、N>0与像素检查通过，不能把E0或第一条提交当成Metal合成/60fps。原UEFI/128MiB限制、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD、物理写入OFF与UFS约束保持。
