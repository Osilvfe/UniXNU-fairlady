# Run208：Turnip 发包清单与整批预检

不是只补Run207新拒绝的70d90001。扫描固定编译Mesa全部Tu源码，304处tu_cs_emit_pkt7常量直发点共53个名称、52种opcode，全部进入显式dispatcher并有正常样例；22处动态state-load/generic发包调用单独列出，builder的CONTEXT_REG_BUNCH也有正常样例，受同一个dispatcher约束。清单、源位置与hash在analysis/native-packet-tests.json，74项输入固定在reference/control-inputs.json。实际shader/descriptor语义与完整Vulkan运行不由这份静态清单保证。

成组补齐：
- A8xx CP_BARRIER只允许实际emitter的单词1；pipeline counter仅开放0x380..0x395读取。可写低寄存器仅A8xx用户scratch 0x82a..0x82d/0x830..0x834，不能写时间/统计/内核寄存器。
- 5/7/9词CP_MEM_TO_MEM按DOUBLE决定4/8字节，逐个源/目标检查owner与读写权限；补足onchip/RAM事件、poll/wait、scratch/RMW、间接draw/dispatch的长度/跨度/stride检查。
- 按实际Tu辅助包补VSC/resource/conditional/state-load等显式分派；SET_PSEUDO_REG仅允许8/9/10三种VSC基址，SMMU/context-save/bindless selector等不扩权。KMD amble类型3、映射表/上下文切换/保护模式和未知包仍拒绝。

原快照遇首错即返回，改为在安全可解析的长度边界继续检查后续包、其他IB/DrawState/amble及同批其他buffer；若长度已破坏，仅停止该块。整批任一失败都不seal、不推进fence、不送GPU。保存最多5个不同拒绝头，在原第五行显示GPUE CHK n=… h=…，n=5表示5项或更多；不增HUD行或滚屏，首个b仍保留。成功则清CHK，恢复原摘要。seal/execute也拒绝带未消除校验错误的根流。

83组正常包覆盖56个数值opcode（含额外兼容接口），坏字段/长度/owner/RW/边界/保护项回归，以及128种opcode×0..31词×4种数据模式的ASan/UBSan短形状测试通过。执行真实emit_counter_barrier与原A8xx prologue/execute函数，确认0x70d90001、后续统计读、多错误嵌套图遍历。主机不是GPU模拟验收，不能证明所有包变体或任意shader安全，也不绕过拒绝来追求计数。

构建python patches/run208/build.py，之后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run208/UniXNU-fairlady-run208-turnip-metal-boot.img。失败拍GPUE/CHK＋GPUR两行；看全部h和b/op/q，不必等待Hello。完整通过仍需M650f/E0/b0/q=N/N、N>0。

真实Turnip/probe/签名/trust/addon复用Run207原字节。原Run36 UEFI/封装/128MiB上限、4GiB/1GiB RAM Data/init208、UFS期限/无重试、触控/原panic/六行HUD/物理写入OFF、WC映射和未知DMA引用保留不变。原发布物保持。
