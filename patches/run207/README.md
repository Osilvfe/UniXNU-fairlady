# Run207：Turnip A8xx 命令起步与 amble 生命周期

Run206实测kg3、cm5/5/0，标准BO映射门控已确认修复。新失败是b709b0002、op5/e00002c7、q0/0：快照校验器拒绝CP_BV_BR_COUNT_OPS后返回Unsupported，尚未发送GPU；不是新增硬件/SMMU故障。

本轮按实际已编译Mesa/生成PM4头补四种有类型的控制包：BV/BR计数操作、CCHE invalidate、CP_SET_AMBLE、tracked寄存器写。完整限制长度、已知字段、16位BR offset、tracker及原绘图寄存器范围，已有CP_THREAD_CONTROL也校验线程与合法flags。不是整个opcode随意放行。

重点一并处理后续amble：只允许用户类型0/1/2，内核KMD类型3禁止。所有非空amble从当前owner已映射BO递归复制、验证、重定位到私有不可变快照，保留8层/1MiB预算。空amble只允许零地址，错误指针/保留位/短BO/循环/预算溢出均拒绝。

为避免GPU保存的BR/BV amble/draw-state地址在下次重用快照或关闭session后悬空，根命令追加21词内核固定清理尾：双线程同步、WFI、清draw-state、清三种用户amble，回BR后才允许原父流写私有完成fence。提交前逐字验固定尾与根IB范围；未知完成仍保留arena/BO/引用并poison，不提前释放。清理在原私有根区，不扩大32词raw上限，原19词HWSCHED封套不变。

真实Turnip/probe/签名/trust/addon原字节复用，原已修复映射授权与WC合同保留。原Run36封装/UEFI/128MiB上限、4GiB/1GiB RAM Data/init208、UFS 30s无重试、触控/原panic/六行HUD/物理写入OFF不变。

test-native-control.py执行固定Mesa tu_init_hw尾段及真实tu_cs辅助函数/生成PM4常量，重现709b0002和后续BR/BV amble；验证递归快照不受原BO覆写影响、KMD/坏字段/地址/循环/预算拒绝、清理顺序与生产FairladyGpuNativeExecute成功/超时/未知DMA保留。主机不执行真实GPU。

构建python patches/run207/build.py，后接audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run207/UniXNU-fairlady-run207-turnip-metal-boot.img。仍看完整GPUE/GPUR，目标b0、op无新拒绝且q不再0/0；完整验收必须M650f/E0/b0/q=N/N、N>0，不把第一次提交或E0当成Metal成功。
