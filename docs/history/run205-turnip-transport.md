# Run205：取得 Turnip 内部原始映射错误

## Run204结果与纠正

21:44照片仍为GPUE Vulkan(VkResultCode(-5))，GPUR M6501/E6501/b0/op18/0/q0/0/r0/cm0/0/0。共享BO源码合同修复尚未解除该错误，也没有证据证明实际执行了该分配路径。cm仅记录进入本地map函数且已返回的RPC，0/0/0不能推导为没有租约请求或没有尝试IPC。保持原修复但不继续猜改GPU硬件/VM/安全开关。

证据在patches/run205/hardware-run204-20261108-2144.json，同轮analysis/hardware保留原照片；原Run204发布物不变。

## 原始用户态核对

提取同版21H461的.05缓存，核对原UUID/签名页，并使用已有.34/.52 linkedit解析真实导出树。IOConnectMapMemory64在0x18ffdd444跳至0x18ffd77ec，主体打包MIG2863；本地device.defs/device_server亦为2863。它不是不实现功能的空壳，也不能只因cm为0就认定应改缓存属性或禁用更多沙箱。这里只确认静态协议号与函数实现，未声称验证全部动态IPC。

可复核脚本patches/run205/inspect-iokit.py，完整反汇编/原签名页资格在analysis/iokit-map-disassembly.json。没有替换系统IOKit或原dyld缓存。

## 本轮变更

- 真正重新编译Turnip Darwin backend单个ARM64对象并重链dylib；固定原源码、编译/链接配方与输入hash，566个其余对象/档案不改，原Run199构建仍保留。所有输出位于独立run205支持目录。
- 在实际Native RPC调用后记录原始返回值，保留最初失败；CPU-map单独记录BoCpuMap租约返回（cpu1）及IOConnectMapMemory64返回（cpu2）、原始kr、实际/所需长度和地址是否非零。首个CPU失败原子发布后不可覆盖。
- 泛化6501/Vulkan错误才通过真实导出的有界tu_fairlady_boot_error转换成TU摘要；原dyld/签名/其他阶段错误仍保留。清理方法返回0不再掩盖首因。
- 修复已确认的清理隐患：成功但过短的映射先IOConnectUnmapMemory64，再释放CPU lease；撤映射失败则保留lease。不能把这个源码问题直接定为当前实机根因。

原Native ABI、共享BO、私有命令/fence、import、SMMU/TLB、PM4及未知DMA保留不变。原库和探针签名输入发生合法更新，只替换自己的两个精确trust条目，苹果模块/原条目保留；不关闭签名/全局沙箱，不引入新用户映射API绕过未知拒绝。

## 验证与观察

生产RPC包装和CPU mapper的ASan/UBSan覆盖lease失败、MIG错误、零/短映射、撤映射顺序、撤映射失败保留、正常/fixed地址和摘要缓冲区边界；反向补丁逐字验证其他Turnip源码不改。原GPU/Surface/worker/共享BO/库预检/沙箱例外/根盘签名回归继续运行。主机不执行真实iOS IPC或GPU shader，当前-5根因仍待实机原始错误确认。

只换boot：artifacts/current/run205/UniXNU-fairlady-run205-turnip-metal-boot.img。100,225,024字节，SHA256为095e03773d9d3c625bc062299e2fd0084d2c11d1e65846134a56945ad9148b15。一个Turnip对象/真实dylib与12个内核对象源码编译/重链、原回归/新增生产mapper ASan/UBSan、Run36封装/两个自己的trust条目/4KiB签名及压缩表/指令审计通过。预链接仍128,094,208字节，余量6,123,520字节。源码归档在out/current/run205/analysis/source-snapshot.tar.gz。原Run36 UEFI/128MiB限制、根盘、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD、物理写入OFF与UFS期限/无重试保持。

只拍完整GPUE＋GPUR。TU cpu=1看BoCpuMap kr，cpu=2看映射kr及n=实际/所需、a=非零地址；rpc显示最初失败Native方法/返回值，否则为最近调用，c为Native RPC累计数。kr为原始十六进制IOReturn/Mach返回值，不是Vulkan -5。成功仍要求M650f/E0/b0/q=N/N且N>0；本轮不是已修复当前-5或已取得Metal资格。
