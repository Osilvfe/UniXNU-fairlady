# Run162：接入真实安全内存后端

本轮在Run161基础上接入实际IOKit和SCM，不再只编译一个未实现的Port合同。
23:09实机已到`GPUS READY s=8/0 b=1 pt=4/4 data=319 cb=2 sid=2 on=1`；照片alive=7，用户随后确认alive仍增长。
只证明真实后端完成且未立即崩溃，没有证明secure DMA、CP执行、GPU渲染或900e的唯一原因。
证据：`patches/run162/hardware-20261105-2309.json`；照片哈希已记录，原发布boot与768文件源码归档保持不变。
下一版见[Run163安全CSW与HFI START](run163-hfi-secure-csw.md)。

## 实现

1. 在已验证的供电、时钟、TCM和GMU/SID5内存准备之后，确认CM3 reset=1且GX仍处于collapsed。
2. 用独立、连续、已prepare的IOKit描述符分配319页数据、32页页表容量和1页元数据。
   只清零/发布自有页，检查36位PA、4KiB对齐、真实连续长度及与GMU arena/页表互不重叠。
3. 用真实ArmSmmu4K构造安全VA 0x100000000起的319个privileged RW/NX页；尾部不映射。
   按硬件IDR2决定IAS，保护页表只分享实际可达的table_pages，不分享整个普通GMU arena。
4. 在任何归属移交前扫描SID2路由/空闲context/ASID；任何精确或掩码匹配的现有SID2都拒绝接管。
   排除CB0/1和所有已路由/已启用bank，保留SID0、SID1、SID5。
5. 查询并真实调用SHM bridge enable/create，以HLOS=3和RW=6注册独立元数据页。
   handle取实际x2返回，成功handle为0也不擅自判失败；不以普通RAM假装注册成功。
6. 每个安全页表页真实移交为HLOS RW＋CP_PIXEL RO；全部通过后，数据页独占移交CP_PIXEL RW。
   移交后不再CPU读写数据；描述符常驻并保持prepare，不释放、不复用、不自动回滚。
7. 再次核对空闲资源和冷态，按实际DT的SID2 ACTLR=0x32b配置独立stage1上下文。
   先页表/本bank TLB同步/回读，再启用本context，最后将SID2从fault状态接到真实bank。
   不动全局SMMU控制、不运行ECATS冒充安全取指、不改stage2 VMID，不绕TRUST/PAS13。
8. 稳定显示GPUS READY/STOP后返回。**本版不释放CM3、不发HFI START、不写SQE或WPTR，不执行CP/ZAP。**

不能把这些阶段的READY称为GPU能执行：SID2寄存器与真实归属验收不等于真实secure DMA已完成。
HFI kind5的原拒绝仍保留，本次预分配是对已观察0x1007/0x13f000请求的前置验收，未向固件返回假句柄。
后续接HWSCHED时还须用实际请求的kind/flags/size/align/handle完整匹配，才可复用成功资源。

## 失败生命周期

归属移交/回收的transport或firmware错误会保守标记目标owner未知。
中断/busy耗尽或WAITQ未完成还须保留元数据，禁止下一次覆写。
所有描述符/映射在本版有界常驻，任何失败都不自动free或重新尝试；domain部分写入失败同样持有全部保护资源。
不以CM3 reset单独证明DMA静止：目标是尚未发布的独立新页，移交只在本SID2未发布且GX collapsed时进行。
单次固件SMC是否返回无法由主机有界循环保证；本版不能承诺绝不900e。

Run164纠错：不能将assign_mem的SHM bridge要求推广到PAS。
固定厂商qcom_scm_pas_init_image明确要求独立连续、4KiB对齐、非缓存元数据，且禁止主动注册SHM bridge；
此前认定旧ZAP“缺注册”的推断错误。本版不调用PAS，未执行该错误方案；Run164按厂商例外处理。
签名ZAP、CP后认证顺序保持，禁止以直接写TRUST_CNTL替代。

## 本地验证

`patches/run162/test.py`直接包含生产`GpuSecureMemory.cpp`，仅替换IOKit和硬件边界。
21组覆盖成功/零handle、分配/prepare/短连续段/重叠、非冷态、SID2精确/掩码冲突、ASID冲突、
bridge查询/enable/create失败、部分页表/数据移交失败、pending元数据、资源变化、
寄存器回读失败、TLB超时及真实fault位；FORMAT 0x400不当fault。
使用真实4K页表构造器独立逐页走查319个RW/NX PTE及未映射尾部。
模拟成功移交数据时用mprotect(PROT_NONE)硬性禁止CPU访问，检查后续生产路径不再触碰数据。
ASan/UBSan通过，真实XNU SDK内核对象编译通过；并非只做freestanding声明检查。

增量构建只重编BootProgress banner、GPU worker和新后端，复用其余冻结对象，完整重链接内核。
新worker的未定义符号检查须包含FairladyGpuSecurePrepare，且不再引用GMU启动、GPU执行或轮询入口。
独立拆包核对正确Run36 header/shim/UEFI/DTB/signature，以及与Run160完全相同的FAT配置、ADT、trust和RAM Data。
不修改任何已有发布镜像或归档；报告在`out/current/run162/analysis/`。

## 测试关注

镜像：`artifacts/current/run162/UniXNU-fairlady-run162-secure-memory-boot.img`。
90,537,984字节，SHA256为`1eedc1af2f89ab8d6bb3ae99c9d277c1cfb85b9692b0918aae9501ae28b4a278`。
上述21组测试、实际SDK编译、完整重链接和独立拼接验证均已通过；硬件前置及后续存活已获得上述实机证据。
只换boot，21H461根盘与unixnu分区不动；未通过ADB刷写、重启或采集dump。

成功末行：`GPUS READY s=8/0 b=1 pt=T/T data=319 cb=C sid=2 on=1`。
T通常为3或4，取决于实际IAS；C>=2且由空闲资源决定。
这时等待约20秒，看alive继续增长即可，不期望GPU新帧或Hello动画加速。
失败末行：`GPUS STOP s=P/E ... smc=transport/firmware q=...`，保留这一整行及后续是否继续计时。
若停在SMC/checkpoint后900e，最后标记仍不是故障PC；无需采密文dump。

阶段P：1=冷态/原内存前置，2=独立分配/页表，3=只读SID2规划，
4=真实SHM bridge，5=逐页共享页表，6=独占数据页，7=SID2上下文，8=本轮完成。
没有新增滚屏或HUD行；SMC只在阶段变化时重绘一次，避免每个查询/每页刷屏。
