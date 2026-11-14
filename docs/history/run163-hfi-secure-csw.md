# Run163：真实安全CSW回复与完整HFI START

前置：[Run162](run162-secure-memory.md)实机已到GPUS READY，4/4页表共享、319页数据移交、SID2/CB2启用；
用户确认后续alive仍在增长。该证据不能证明实际secure DMA或CP取指，也未定位旧900e的唯一根因。

实机更新：23:47照片显示`HFI READY s=12/0 ack=7 aq=1 sec=1 mem=10 rq=10 rst=0`，alive0x26（38秒）。
真实保护CSW回复和完整七ACK握手已通过；这仍不是secure DMA、CP执行或渲染证明。
证据见`patches/run163/hardware-20261105-2347.json`。原boot与907文件源码归档不覆盖，下一版见[Run164](run164-hwsched-cp.md)。

## 本轮改变

1. 保留Run162的真实IOKit、SHM bridge、归属移交及独立SID2前置；不再完成后立即返回。
2. 普通分配器仍拒绝kind5/secure标志；仅在HFI完整解码且错误为原安全白名单90时允许独立CSW合同分流。
   唯一允许kind5、flags=0x1007、size=0x13f000，alignment高16位为0、两个幂次字节<=21。
   错误版本、字数、包类型和其他原始协议错误不豁免。
3. 真实保护资源和SID2当前寄存器必须仍有效，才能绑定非零的实际gmuHandle。
   返回GPU地址0x100000000（低32位0、高32位1），hostHandle等于该请求的gmuHandle，gmuAddress仍为0。
   这是已经映射的319页CP_PIXEL RW数据，不是普通RAM或合成secure handle；不是SHM bridge handle。
4. 独占一个CSW租约；重复相同handle/align请求幂等回复，不重复分配、移交或计数。
   不同handle、已有错误地址、gmuAddress、首请求非零hostHandle以及不匹配alignment拒绝。
   实际覆盖范围必须满足请求的VA和size对齐，不能把319页虚报为更大的对齐分配。
5. 恢复HWSCHED、KPROF、CORE、AQE feature29=1，再发START并处理请求；不再走Run160的hostRing隔离分支。
   正常应取得PERF/BW/HWSCHED/KPROF/CORE/AQE/START共七个成功ACK。
6. START成功后每100ms检查GMU/HFI与secure SMMU，继续服务受限请求；发现变化/真实fault则受控停止并复位CM3。
   失败后仍持有保护描述符和元数据，不free、不重试移交、不把CM3 reset当作DMA静止证明。
7. 保持六行HUD，只替换末行HFI READY/STOP/FAULT；不加滚屏，不影响CPU显示、触控和panic。

源码仍不调用SQE/CP执行入口，也不执行ZAP/PAS13或改TRUST_CNTL。
Run164纠错：此前“旧ZAP元数据须注册SHM bridge”的判断错误；固定厂商qcom_scm_pas_init_image明确禁止这样做。
PAS自行处理临时保护，须使用独立、连续、4KiB对齐、非缓存页，不同于assign_mem参数元数据。本版没有调用PAS，因此未执行该错误方案。
即使START成功，仍需后续CP真实写回、fence及渲染器/呈现链验证，不能称GPU加速可用。
此外，HFI READY但sec=0只表示START有ACK，不能算保护CSW请求已验证。

## 参考与验证

依据固定厂商graphics源码`d447f713d6403f707a2910383495f4ada98cfa4d`：
`adreno_hwsched_process_mem_alloc`返回真实gpuaddr并将host_mem_handle设为gmu_mem_handle；
`mem_alloc_reply`保留完整描述符、请求头和回复序列。13份既有参考原字节逐项哈希通过。
SCM/SHM bridge/SMMU来源继续使用Run161清单及Run162真实后端，不把旧通用SMMU文件误归类为厂商扩展。

- 21组直接包含生产GpuSecureMemory.cpp的ASan/UBSan模型，保留真实4K页表构造器及移交后mprotect(PROT_NONE)。
- 生产exported API验证真实64位地址、幂等绑定、九种非法变更及十二种SMMU寄存器变化；无新增SCM或CPU数据页访问。
- 两种请求wire格式×全部256个队列位置，共512次完整安全START，包含重复CSW请求及高32位为1的回复。
- 15种错误合同/协议/未就绪负例，包括错误版本、长度、包类型、flags/size/kind/handle/address/alignment；全部拒绝并复位。
- 六组既有HFI boot/start/AQE/AQE-off/CSW/fault回归使用新GmuBootSeq.h；三个fixture与Run160原字节一致。
- 实际XNU SDK编译四个变更对象：BootProgress.o、GpuStart.o、GmuBoot.o、GpuSecureMemory.o，完整重链接。
- 生产worker符号必须含SecurePrepare、GmuBoot、GmuPoll，不含GpuExecute/GpuCheck；GMU适配器实际链接安全分配API。
- 独立拆包核对Run36 header/shim/正确UEFI/DTB/signature，与Run162逐字节比较配置、ADT、trust、RAM Data及用户态组件。

以上本地验证已通过，后续照片另确认了硬件START及保护CSW回复；尚无secure DMA或CP证明。构建期间没有操作手机、ADB、刷写或采集dump。
报告在`out/current/run163/analysis/`；旧Run160/162 boot及源码归档不覆盖。

## 镜像与观察

`artifacts/current/run163/UniXNU-fairlady-run163-hfi-secure-csw-boot.img`

90,542,080字节；SHA256：`0edfc8768f47ed5fcb5c133e62a21f1852a97c06b3f70ce6654f328c02c6aceb`。

只换boot，当前21H461根盘和unixnu分区保持；4GiB RAM、1GiB RAM Data、init208、cpus1、物理写入OFF不变。
预期末行：`HFI READY s=12/0 ack=7 aq=1 sec=1 mem=... rq=... rst=0`。
看到后确认约20秒alive继续增长即可，不期待GPU新帧或Hello动画提速。
若`HFI STOP`/`HFI FAULT`，拍完整末行并说明后续是继续计时还是900e；无需密集拍照、等数分钟或采密文dump。
仍为`GPUS STOP`则是真实安全前置未通过；最后一屏依然不是故障PC。

阶段：6 PERF、7 BW、8 HWSCHED、9 KPROF、10 CORE、14 AQE、11 START服务、12就绪、13运行故障、15安全上下文变化。
结果89=请求/租约不一致，90=不支持的保护合同，118=真实保护资源/上下文失效，119=实际覆盖不足以满足对齐。
其他既有协议/固件错误保留原值；不擅自放宽未知kind或secure大小以继续启动。
