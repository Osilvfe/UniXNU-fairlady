# Run205：Turnip映射原始首因／短映射回收

Run204仍是Vulkan -5、M6501/E6501、q0/0、cm0/0/0。cm只统计进入本地IOKit函数后返回的结果，不能据此排除BoCpuMap失败、前置IPC拒绝或尚无返回。原共享BO修复没有解除本次错误，不再凭同一个泛化结果猜改VM/供电/沙箱。

inspect-iokit.py读取并验证同版21H461缓存的UUID和原始签名页，导出目标IOConnectMapMemory64跳板与主体反汇编：它发送标准MIG2863，并非空壳；与本地device.defs的例程号一致。这不等于实机IPC已通过。分析文件在同轮analysis/iokit-map-disassembly.json，原系统文件不改。

本轮真正重编译Turnip的tu_knl_darwin.cc对象并重链dylib，其他566个对象/档案逐字复用。所有Native RPC记录最初失败返回值；CPU租约和IOConnectMapMemory64分别记录阶段、原始kr、实际/所需长度及非零地址。首个CPU失败在原子发布后不可覆盖，清理成功不再掩盖首因。只有6501阶段的泛化Vulkan错误才从导出的有界函数读取TU摘要，dyld/签名/AIR等原错误不替换。

顺带修复真实源码隐患：IOConnectMapMemory64成功却返回过短映射时，先撤掉实际映射再释放CPU lease；撤映射失败保留lease，不冒充释放成功。未以此认定当前实机必然就是短映射。

build-turnip.py只在独立out/build-support/run205重编译/重链，保留原源码/对象/库。新的库和探针按原4KiB页签名，精确替换自己的两个trust条目，苹果模块保持；固定库mmap例外的身份随新签名输入更新，不扩大范围。

test-turnip.py执行生产RPC包装和CPU映射函数的ASan/UBSan正反例，覆盖租约拒绝、MIG错误、零/短映射、成功回收、回收失败保留、正常/fixed映射和摘要边界；主机不运行真实iOS IPC/GPU。原GPU/Surface/共享BO/沙箱/签名回归保持。

python patches/run205/build.py；随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run205/UniXNU-fairlady-run205-turnip-metal-boot.img。失败拍完整GPUE的TU cpu/kr/rpc/c/n/a与GPUR。cpu1为BoCpuMap租约返回，cpu2为完整映射调用返回；rpc优先最初Native失败，否则最近调用。n为实际/所需bytes，a为地址非零标志。没有通过就不宣称Metal渲染成功。
