# Run204：Native共享BO／一致CPU缓存属性／映射结果闭环

Run203照片已越过库加载拒绝，实际错误为Vulkan(VkResultCode(-5))，即VK_ERROR_MEMORY_MAP_FAILED；M6501/E6501、q0/0。外部方法op18/0只代表Note，无法覆盖IOConnectMapMemory RPC的失败。证据见hardware-run203-20261108-2115.json，原Run203发布物不改。

按固定上游NativeAdrenoMemory.cpp的systemDescriptor/allocateSystem方式替换公共BO的wired-kernel/Device分配：由无初始task映射的pageable命名VM对象分配、prepare固定实际页，再建立kernel WriteCombine映射，用户也映射同一descriptor的WriteCombine视图。pageable是对象分配方式，不是让GPU使用未固定页面；逐页物理审计、双CB/SMMU/PTE、cache/barrier和未知DMA保留不变。私有命令/fence arena沿用原Device路径，import仍固定调用任务的原页，不重新分配或复制。

仅本驱动IOKit CPU-map RPC增加同一owner/current/目标task、原签名探针、WC模式、已知flags与页对齐检查。原IOKit map实现与其他client不变；返回descriptor必须为有lease的公共BO、非import、精确长度。继续复用同一descriptor，保证原unmap与其身份一致。

GPUR尾部增加cm=成功映射数/已返回RPC次数/首个IOReturn错误，不增HUD行。记录的是完整map RPC结果，不是仅BoCpuMap或clientMemoryForType成功；Vulkan错误仍由原GPUE显示。0/0/0只说明尚无返回结果，可能未调用或调用未返回，不能误判成映射成功。

test-native-memory.py提取生产create/describe/destroy、clientMemoryForType、owner策略、结果回调和原IOUserClient::mapClientMemory64，主机ASan/UBSan覆盖257个离散页、共享/私有/import隔离、lease/资源生命周期、分配/固定/映射/短页/complete/未知撤映射失败；反向补丁验证其余IOKit源逐字未变。主机VM是模型，不宣称运行了iOS VM或GPU。

python patches/run204/build.py；随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run204/UniXNU-fairlady-run204-turnip-metal-boot.img。失败拍完整GPUE＋GPUR（含cm），成功仍要求M650f/E0/b0/q=N/N且N>0。原UEFI、压缩空间、签名/沙箱例外边界、根盘/触控/原panic/物理写入OFF保持。
