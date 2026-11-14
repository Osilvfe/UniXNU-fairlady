# Run203：已签名探针与单一 Turnip 库的 mmap 授权

Run202照片已确认真实库完整性预检通过，dyld明确报告file system sandbox blocked mmap，GPUR为M6501/E6501、q0/0。op18/0只代表最终Note，不能当作Vulkan设备创建。照片与哈希记录在本目录hardware-run202-20261108-2050.json，旧发布物不改。

本轮保留缓存DumpPanic启动和原探针身份检查，不禁用整个沙箱。GpuProbeLaunch.c仅对同一root/PID/uniqueid/已签名执行vnode探针、同一RAM Data上的精确路径vnode、root0755/精确大小、有效ARM64/4KiB签名blob及固定Turnip CDHash授权。只接受只读FD、private文件映射及R/RW/RX保护，拒绝W+X、shared/anon/JIT/resilient/未知flags、未对齐或文件外offset。

library-mmap.patch只改原mac_file.c的mmap分派。仍调用全部MAC回调；仅对上述身份的Sandbox EPERM/EACCES给出局部例外。AMFI及其他策略错误、其他策略的maxprot缩减、原VM/逐页签名路径保持；例外后的maxprot还与请求保护相交，不授予W+X或恢复其他策略移除的权限。不修改library-validation钩子，不加platform/no-sandbox/disable-library-validation entitlement。该局部映射确实不再执行原Sandbox拒绝结果，不能描述为完全零策略变化。

reference/mac_file.c与原编译配方固定保存。test-mmap.py提取实际生产身份函数与MAC分派执行ASan/UBSan正反例，并反向应用补丁逐字验证其余源未变。原GPU/Surface/worker、库完整性、Native范围和签名表回归保持。用户探针、Turnip二进制与信任bundle可逐字复用，不换第三方shader栈。

构建：python patches/run203/build.py；随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run203/UniXNU-fairlady-run203-turnip-metal-boot.img。失败仅拍完整GPUE/GPUR，成功仍需M650f/E0/b0/q=N/N且N>0。库加载通过不等于真实Metal绘制或系统合成已通过。
