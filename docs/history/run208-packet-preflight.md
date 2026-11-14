# Run208：从逐包试错改为发包清单与整批预检

Run207照片为M6501/E0/b70d90001/op5/e00002c7/q0/0/cm5/5/0/kg3。原0x709b0002已越过；新0x70d90001对应A8xx CP_BARRIER单词包，固定Tu查询emitter在WFI后发送payload1。仍是发送给GPU之前的校验拒绝，不是实机GPU超时。原照片、hash与判断在patches/run208/hardware-run207-20261108-2320.json。

## 不再只补当前第一个包

扫描固定实际编译Mesa的全部Tu .cc/.h，304处tu_cs_emit_pkt7常量直发点共53个名字、52种opcode。每个都要求进入显式dispatcher，且至少有一组正常样例；22处动态stage-load/generic发包点另列，builder的CONTEXT_REG_BUNCH也有正常样例，仍受同一dispatcher约束。完整源位置和hash见analysis/native-packet-tests.json，74项固定输入见patches/run208/reference/control-inputs.json。不存在为了让清单归零而将未知包default放行；default仍拒绝。

成组修复当前屏幕后可静态确认的缺口：
- CP_BARRIER只接受实际emitter的单词1；A8xx pipeline counters 0x380..0x395只读。可写低寄存器仅四个global scratch与五个pipe scratch，计数器/时间/内核控制寄存器不变为可写。
- CP_MEM_TO_MEM支持实际5/7/9词、按DOUBLE判4/8字节，逐个源/目标核对owner/跨度/读写；不再把它固定看作5词8字节。
- onchip/RAM event按实际源类型、长度和4/8/24字节写入范围分类；补wait/poll、scratch/RMW、直接及间接draw/dispatch、资源列表等实际辅助包的显式检查。
- SET_PSEUDO_REG只允许实际VSC 8/9/10三类owner可写BO基址，不开放SMMU_INFO、context-save、secure、counter或bindless pseudoreg。KMD amble3、SMMU/table/context-switch/保护模式及未知包仍拒绝。资源列表仅当前直接/LRZ形式；不能假装支持未实现的间接bindless变体。

## 整批失败收集

快照不再遇首个可解析错误就立刻返回：在头/长度仍能安全定位时检查后续包，继续其他IB/DrawState/amble和同批其余buffer；长度已损坏时只停止该块，不猜测下一条地址。所有owner/范围/深度和1MiB预算保留。

整批只要一个失败就返回Unsupported，不seal、不推进设备fence、不发送任何GPU工作；seal/execute也拒绝尚带校验错误的根流。保存最多五个不同拒绝头，原第五行改为GPUE CHK n=… h=…，n=5表示五项或更多。首个GPUR b不被覆盖，成功时清CHK，不增加HUD行/滚屏。这样硬件侧若仍出现未覆盖变体，一张照片可包含多处拒绝，而非每轮只看第一处。

## 验证范围

83组正常包覆盖56个数值opcode（含四种额外兼容接口），覆盖固定发包种类；另有坏字段/长度/寄存器/owner/RW/跨度/stride/保护项正反例和128种opcode×0..31词×4种数据模式的ASan/UBSan短形状测试。执行真实emit_counter_barrier及后续A8xx计数读序列，验证跨嵌套图收集多个错误。原A8xx prologue、amble重定位/双线程清理、生产execute未知完成保留、Surface/VM/签名/根盘回归继续执行。

这不是运行完整Vulkan，也不是证明所有合法变体已可用。shader、UBO/纹理/bindless descriptor和动态状态里的全部内存语义不能由opcode清单保证；现有接口仍只服务原root/精确签名探针，不扩成任意用户态原始命令接口。主机测试不能代替手机固件、shader执行和像素验收。对于尚不清楚或超出当前Native合同的字段继续拒绝，而非为了q增长关闭校验。

## 发布与观察

只换boot，继续原21H461根盘：artifacts/current/run208/UniXNU-fairlady-run208-turnip-metal-boot.img。100,233,216字节，SHA256 de22403e62a3a96792d47c3660fd12cb02bd7e990a7b5256530be0d6ffec0756。13对象源码编译/重链、原回归/新增ASan/UBSan、Run36拼接/签名/指令/只读压缩策略审计通过；预链接128,110,592字节，128MiB余量6,107,136字节。源码归档out/current/run208/analysis/source-snapshot.tar.gz。

失败拍完整GPUE/CHK＋GPUR，保留全部h、b/op/q，不必等待Hello。最终仍需M650f/E0/b0/q=N/N、N>0及像素验收。原真实渲染器/probe/签名/trust/addon逐字复用；Run36 UEFI/128MiB限制、4GiB/1GiB RAM Data/init208、UFS 30s/无重试、WC与映射定向授权、触控/原panic/六行HUD、物理写入OFF和未知DMA引用保留不变。硬件待测，旧发布物不改。
