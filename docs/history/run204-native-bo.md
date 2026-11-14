# Run204：修复 Native 公共 BO 的 CPU 映射合同

## 已确认的进展

21:15的Run203照片显示GPUE为Vulkan(VkResultCode(-5))，GPUR为M6501/E6501/b0/op18/0/q0/0/r0。真实库加载已通过，并进入Metal runtime的Vulkan device-open阶段；-5是VK_ERROR_MEMORY_MAP_FAILED，不再是dlopen/沙箱文件映射拒绝。未发生shader提交，不能称作渲染成功。op18/0仍只代表最终Note，不代表其他RPC正常。

照片和哈希在patches/run204/hardware-run203-20261108-2115.json及同轮analysis/hardware；Run203镜像、源码和冻结归档保持。

## 源码发现与修复

原公共BO使用kernel_task的wired IOBuffer和kIOMapInhibitCache（Device属性），直接把该descriptor交给用户；Turnip却通过IOConnectMapMemory64请求kIOMapWriteCombineCache（Normal non-cacheable）。两种CPU内存属性不是同义词，不能依赖映射时改变既有内存entry，也不宜让普通memcpy/未对齐shader数据访问Device内存。

固定上游参考patches/run199/reference/upstream/native-adreno/NativeAdrenoMemory.cpp的systemDescriptor/allocateSystem明确先创建未映射的pageable命名对象、prepare固定页面，然后让所有CPU视图采用同一内存entry及缓存属性。本轮移植这条公共BO路径：

- TASK_NULL、kIOMemoryPageable/WC对象，prepare之后创建kernel WC映射并检查实际物理页；用户映射同一descriptor，kernel/user属性一致。
- 页仍被固定到GPU使用结束，所有实际PA/尺寸/权限、SMMU双context/TLB及未知DMA隔离保持。没有启用OwnedCoherent或伪造GPU缓存一致性。
- 私有1MiB命令/fence arena仍沿用原分配，绝不通过公共token暴露；host import仍固定原调用任务页面，保留原缓存维护，不复制成另一个BO。
- 公共视图必须为有效lease、非import、精确descriptor长度。map/unmap复用同一descriptor，不临时重建失去身份关联的物理视图。
- 仅Native client的map RPC检查当前/目标owner task、固定签名探针、WC模式、允许flags和地址对齐；其他IOKit client走原路径，不放宽Mach/IOKit全局沙箱。

这是已发现的源码合同不一致修复，并非宣称单张照片已唯一定位到IOKit内部哪一条拒绝。新的完整RPC结果记录避免下一次仍只有泛化Vulkan -5。

## 本地验证与边界

test-native-memory.py执行实际生产分配/描述/销毁及client方法，并执行原IOUserClient::mapClientMemory64主体；仅VM/descriptor底层为主机模型。覆盖257离散页的准备与映射顺序、共享与私有/import隔离、owner/cache/flags、精确长度、lease保留、分配/prepare/map/短span/complete失败、未知GPU撤映射保留及其他client不变。原GPU/Surface/worker、库预检、沙箱例外和签名表回归继续运行。

正确Run36 UEFI/shim/DTB/尾签名/FAT、UEFI128MiB读限制、4GiB RAM/1GiB RAM Data/init208、原根盘/触控/panic/六行HUD、物理写入OFF、UFS30秒期限/无重试均保持。用户态探针、Turnip和trust不换字节，不用重刷根盘。

## 镜像与屏幕

只换boot：artifacts/current/run204/UniXNU-fairlady-run204-turnip-metal-boot.img。100,229,120字节，SHA256为83980dc4e912d8a08c293ad5ab030c11e11bdd16cb95d9ff2b0fc21130be8c3c。12个对象实际ARM64重编译/重链，原回归/新增生产内存与RPC回归ASan/UBSan、Run36封装/签名及压缩表/指令审计通过；原签名探针、Turnip库和trust与Run203逐字相同。预链接仍128,094,208字节，128MiB限制下余6,123,520字节。源码归档在out/current/run204/analysis/source-snapshot.tar.gz。硬件待测，不宣称Metal或系统合成已通过。

只需完整GPUE＋GPUR，保留新尾项cm=成功数/已返回RPC次数/首个错误（原始IOReturn为十六进制）。cm=1/1/0才说明至少一次完整CPU映射成功；0/0/0仅表示尚无返回结果，可能未调用或调用未返回，不能算通过。若仍M6501/E6501，结合cm与真实错误判断后续；最终离屏目标仍为M650f/E0/b0/q=N/N且N>0，测试完成后q不增长正常。
