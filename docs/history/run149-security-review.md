# Run149实测与安全参考核查

后续补充：用户新增的13T成功仓库使用AP ring、不启用HWSCHED，并仍认证签名ZAP。
本文protected-memory缺口针对完整HWSCHED/AQE模式，不是所有GPU启动路线的共同前置；
替代路线与固定版本核查见[SM8750参考](run149-pagani-reference.md)。本轮仍无A840v2执行成功证据。

2026-11-04 22:48，用户报告再次崩溃，最后屏幕为
`GPUX live s=26 W=3d7e650 v=1`，alive4。
这表示AQE-off已越过START并进入首个RAW/CP阶段；W仍只是doorbell写前记录，不是崩溃PC。
没有记录CP完成或ZAP认证完成，不能断言崩溃发生在该store，也不能认定为ZAP失败。

## 最新myron/a8xx实际上提供什么

本次重新fetch仍为5bbeb3b8d049a637a595090319835a49e58a8b56，源码工作树未改。
NativeAdrenoGpu::start把bootGmu和programSmmu交给board回调，再执行ring/CP init、等fence。
A840 ring/CP/IRQ/timer适配可参考，但没有可直接移植的匹配Gen8.2.1 protected-memory、
secure domain或PAS13/ZAP完整冷启动后端。
A740头文件里定义TRUST_CNTL等常量，不等于实现了安全模式切换。

## 厂商把“安全”分成独立的步骤

| 层 | 匹配实现 | 本地状态 |
| --- | --- | --- |
| 保护内存归属 | kgsl_lock_sgt通过hyp_assign_table将页从HLOS移交VMID_CP_PIXEL，权限READ/WRITE | 尚未实现；普通arena不能冒充 |
| secure GPU domain | gfx3d_secure创建独立domain，设置secure VMID后attach，取得真实context bank | 尚未实现；SID0/5和CP aperture不等于secure domain |
| 安全数据映射 | kgsl_iommu_secure_map使用secure_context；安全flags搭配非安全PT会被拒绝 | 不能放宽kind5/1000掩码替代 |
| GPU退出安全模式 | CP_INIT完成后加载认证签名ZAP，再发CP_SET_SECURE_MODE(0) | 顺序与本地一致，但实机尚无CP/ZAP完成证据 |

源码位置：
- patches/run149/reference/kgsl_sharedmem.c:596，归属移交及失败页保留。
- patches/run149/reference/kgsl_iommu.c:639，secure_map。
- patches/run149/reference/kgsl_iommu.c:2692，secure domain创建与attach。
- patches/run149/reference/kgsl_iommu.c:2460，安全flags/PT检查。
- patches/run149/reference/adreno_gen8_hwsched_hfi.c:2770，CP→ZAP→unsecure。

厂商确有zap_loaded=false时直接写TRUST_CNTL的fallback，
但本板有签名ZAP和认证路径，不能为推进而随意套用该分支；
也没有从当前最后一屏得到将ZAP提前至CP之前的依据。

## 修正当前结论与下一主线

Run147/148证明完整AQE配置会请求真实secure CSW记录，保护内存后端确实是缺口。
Run149仅证明关闭AQE后可以越过该START需求；其首RAW后的崩溃仍存在。
不能将这两件事合并成“已证明secure分配缺失导致当前900e”。

后续必须分别推进：
1. 从匹配厂商实现补全专用自有页、真实ownership移交、secure domain和受控映射，
   不猜VMID数值或bank，不把现有GMU/UFS页转交，不在归属未知时释放页。
2. 独立核查首RAW后的CP取指/数据DMA、地址空间和安全属性，
   不能用ECATS成功或last W作为实际访问权限/崩溃PC证明。
3. 保留签名ZAP、CP后认证顺序、失败资源隔离；不再用普通RAM白名单或假句柄绕secure需求。

本次只读核查参考并更新实测记录，没有构建新boot、刷写或采集900e。
Run149不再标为待测候选，不建议无改动反复复测。
原镜像SHA256 3340f8f10fbe2307c646d52e9fb52273f1917a360a9658645adac88fd2134da2，
原发布快照4089c76b82e3d558dab884cd6fc5f9ecdaa162c10f8ceabae4868970f53f5c7d均不改。
机器可读记录：patches/run149/hardware-20261104-2248.json与security-reference-review.json。
