# Run161：安全内存源码基础，非启动镜像

本轮不改SQE值，不重复构建仅改HUD的boot，也没有操作手机。
`GpuSecureAssign.h`实现可移植的SCM64归属移交编码、调用状态及失败隔离，
尚未接入真实IOKit内存后端、SHM bridge或SID2 domain，因此不启用kind5。
当前最新boot仍是Run160，原镜像和发布归档保持不变。

## 新核对到的厂商合同

- 固定SM8850厂商`arm-smmu.c`把secure VMID传给QCOM页表分配器。
  页表页不是普通HLOS RAM：HLOS保留RW，CP_PIXEL取得RO。
- CSW数据页则由HLOS独占移交给CP_PIXEL，权限RW，不保留HLOS访问。
- VMID为HLOS=3、CP_PIXEL=10；READ=4、WRITE=2、EXEC=1。
  不把这些VMID写入stage1 CBAR.VMID，也不把SID2当作CB2。
- 历史`run160/reference/arm-smmu.c/.h`并非本轮按固定厂商路径重新取得的字节，
  旧文件没有secure VMID扩展；旧provenance不能作为该厂商实现依据。
  不覆盖旧参考、已发布源码或镜像，纠正记录见`sources.json`。
- 七参数SCM把第4个参数起放入扩展区，由x5指向，而非把7个参数塞入x2..x8。
  destination ACL每项24字节，包含ctx/ctx_size/unused的零字段。

## 接口边界

`transfer(port, region, reclaim, workspace, report)`只接收专用已知归属的内存。
它不分配内存、不解引用目标物理地址、不建立SMMU映射、不发HFI成功回复。
`Packet`的256字节是需真实分配并发布的元数据，不是secure目标页。
元数据、目标物理范围必须独立，保留36位PA/4KiB对齐/2MiB上限；
大于4GiB的地址不截断，复现的0x13f000请求可以完整编码。

可信Port必须实现：

| 接口 | 真实后端必须提供的保证 |
| --- | --- |
| `ownsIsolatedRegion` | 验证分配器句柄、专用页和完整范围；排除现有GMU/SID0/UFS等映射；首次移交前已清零、清缓存，并停止CPU使用数据页 |
| `dmaQuiescent` | 验证目标及相关页表无在途DMA/页表遍历，非仅观察CM3 reset位 |
| `publishMetadata` | 核对Packet真实连续PA/大小/生命周期、正确TZ可访问性及cache clean/barrier；需要SHM bridge时须真实注册，不能只返回true |
| `smc` | 标准SCM64调用及完整返回寄存器；保存x6续调cookie；禁止与其他SCM事务/该region和workspace并发 |
| `delayMilliseconds` | busy返回后的30ms有界退避，不能在IRQ关闭/不可睡眠上下文执行整条移交 |

调用者须在整个事务期间串行化并持有region和workspace，禁止外部修改或释放。
移交开始前即标记归属未知；只有transport和firmware均明确成功才更新owner。
所有移交/回收错误保守隔离目标页，不猜测失败后仍归HLOS，不自动反向调用或释放。
中断耗尽、busy耗尽、未实现WAITQ时还须保留元数据，禁止后续请求覆盖它。
单次SMC能否返回由固件决定，调用次数有界不等于硬件执行时间有界。
WAITQ返回2/3尚未实现恢复/唤醒协议，不能当成功。

源码中没有生产Port实现，也没有让模拟Port进入boot。
主机测试中的成功返回只检验状态机，绝非真实ownership、secure mapping或GPU成功。

## 本地验收

```bash
TMPDIR="$PWD/out" python3 patches/run161/test.py
```

检查14份固定参考的哈希和调用链，运行ASan/UBSan模型，
并将相同helper的模板实例编译成freestanding ARM64 Mach-O对象。
覆盖独占数据页/双归属页表的4KiB、16KiB、0x13f000和2MiB范围、
精确ABI字节/扩展参数、非法地址/越界/重叠、错误owner、未隔离/未静止/发布失败、
busy/续调/WAITQ及回收失败隔离、pending元数据禁止复用。
Run160真实服务分配器仍拒绝kind5/0x1007；没有放宽原安全白名单。
报告在`out/current/run161/analysis/secure-assign-tests.json`。

后续是补真实专用分配器/元数据SHM bridge，再以真实共享页表建立SID2独立domain，
最后才接HWSCHED/AQE的kind5请求。完整说明见`docs/gpu-secure-memory.md`。
