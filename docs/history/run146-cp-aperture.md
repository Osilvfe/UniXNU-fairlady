# Run146：补齐CP SMMU安全窗口配置

21:15实测补记：用户报告崩溃，最后GPUX live s26/W=3d7e650/v1；这是doorbell写前记录，
不能等同故障PC或确认写入完成。未取得ACK，不再作为当前候选；后续见Run147。
证据为patches/run146/hardware-20261104-2115.json；原发布镜像/快照不改。以下保留发布时说明。

2026-11-04。Run145用户再次报告900e，末行为
`GPUX live s=26 TX=83 v=d00b83`，alive4。83是十六进制命令ID131，
header为sequence13、11字；不是错误83，也不是ACK。
TX在传输函数之前，照片仍不能确定是发布前还是固件处理阶段崩溃。

## 确认的源码遗漏

重新fetch用户提供的NativeAdreno-myron/a8xx，仍为5bbeb3b。
其CP_INIT包与本地和厂商一致，没有可直接替换的更新，不套用A740 ring启动。

匹配OnePlus KGSL的adreno.c为600以上GPU启用SMMU_APERTURE；
kgsl_iommu.c建立默认表、设置TTBR0后调用kgsl_set_smmu_aperture(user_context)。
底层qcom_scm_kgsl_set_smmu_aperture以MP服务0x0c、命令0x1b配置所选context bank。
本地只建立SMR/页表并做ECATS，没有做这一安全配置。
**SMR和ECATS通过并不证明CP的安全SMMU访问窗口已绑定到该bank。**
这是确定的启动前置遗漏，但尚无明文崩溃PC证明它就是本次900e的因果根因。

## 修复与拒绝路径

GPU SID0表冻结/挂接和逐页校验完成、GX仍collapsed时：
1. 查询0x42000601，参数0x02000c1b。
2. 调用0x42000c1b、arginfo4；arg0为0xffff0000 | 自有GPU bank，
   其余三个参数均0xffffffff。CP aperture register选择0，不配置LPAC。
3. 保留固件x6中断恢复，单次事务最多32次调用；BUSY有界重试一次、等待30ms。
4. 不可用/错误立即返回s21/102，不进入vote、OOB或RAW，无硬编码bank0或未配置继续的fallback。

这不是HOST pipe aperture(0x81c)，也不改GMU SID5/上下文；
SMC返回成功仅证明调用被接受，不把它写成已取得安全寄存器回读。
MMU、固件权限、RAW忙时不读GX、签名ZAP及真实GPU写回检查全部保留。

## 发布闭环与本地验证

仍六行HUD，只有现有末行的变化字形重画：
- TX：传输函数之前。
- PUBLISH：写HFI write-index之前，地址是GMU IOVA。
- W：实际doorbell PA写入之前；NOTIFY：MMIO写和屏障返回之后。
- ACK/BUSY/IDLE沿用Run145。NOTIFY仍不证明固件已经处理。

主机执行真实gpuCommand、HFI排队和MMIO适配器，复现照片的0xd00b83包及4字对齐；
验证TX→PUBLISH→W→NOTIFY→ACK顺序、失败隔离和忙时零GX访问。
独立ASan/UBSan测试覆盖SCM四VAL参数、所选bank、可用性、x6恢复、
32/64位BUSY状态、有界重试、错误及CP门控；旧UFS/触控/panic/权限回归保留。
主机模型不是实机GPU验收。

## 产物

`artifacts/current/run146/UniXNU-fairlady-run146-cp-aperture-boot.img`

90,525,696字节；SHA256：
`9b9f07c1f29c06ab45fb363c3286fa7fffb7ac2eb798f1e9d532b6546aad20a0`。

只换boot，21H461根盘及正确Run36 UEFI/shim/DTB不变；
4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入OFF。
旧镜像和发布快照不覆盖；没有启动/刷写手机，本轮实机待测。
成功仍需s30/0、cp1、zap1、fence47505538全部满足；不是系统渲染或Hello加速。

## 本轮没有取得新dump

主机最初看到900e，但设备在采集器连接前已消失；没有读到新内存，也未发送复位。
之后用户明确要求不再采集，已停止，不要求重新复现。
顺便补齐采集脚本的独立readback/fsync复位门控及损坏文件拒绝测试，
只改善未来工具安全性，不把本次失败连接说成采集成功。
原Run143的67项dump仍仅在本地crash目录，快照不包含原始内存或密钥内容。

来源：`patches/run146/aperture-source.json`；构建/测试入口：
`patches/run146/README.md`。
