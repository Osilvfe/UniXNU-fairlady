# Run203：修复已确认的 Turnip 沙箱映射拒绝

## 实机证据与上游区别

Run202的20:50照片清楚显示GPUE为file system sandbox blocked mmap，GPUR为M6501/E6501/b0/op18/0/q0/0/r0。加载前同一文件的完整SHA256、精确长度、root0755及ARM64 dylib头已通过；不再猜测缺文件、损坏、安装事务或GPU硬件失败。op18/0仅为最终Note成功，Vulkan设备尚未创建。原照片归档及哈希见patches/run203/hardware-run202-20261108-2050.json，Run202发布boot、源码和原归档不改。

固定上游参考patches/run199/reference/upstream/adreno-metal/NativeAdrenoProbeDaemon.cpp明确采用owner launchd job、独立探针身份，说明其运行在系统服务sandbox profile之外。本机21H461 launchd使用缓存任务，沿用原DumpPanic身份才有已验证的启动闭环；no-container不等于移除该服务策略，不能把上游独立daemon与本机缓存身份视为等价。

## 源码修复与边界

不改启动链、原探针身份函数、第三方库或entitlements，不整体关闭沙箱。新增精确库映射资格：

- 当前root与原PID/uniqueid、成功exec记录、CS_VALID/CS_SIGNED、原只读bindfs执行vnode与固定探针CDHash全部满足。
- 映射FD为只读vnode；文件位于原RAM Data，同一规范路径lookup返回同一vnode，root0755、大小精确，ARM64有效签名blob、4KiB页及Turnip CDHash均匹配。用户态完整文件SHA256预检仍保留。
- 只接受private文件的R/RW/RX；拒绝shared/anon/JIT/resilient/其他flags、W+X、非页对齐和文件外offset。RW为写时复制，不回写原库。
- 原mac_file_check_mmap仍迭代全部MAC回调，只有Sandbox返回EPERM/EACCES时才对上述单一映射覆盖该拒绝。AMFI/其他policy的返回值与缩减保护、library-validation和原VM签名逐页验证不绕过。例外后的最大权限与该映射请求相交，不给予可写可执行或恢复先前其他策略删除的权限。

这是真实的局部Sandbox例外，不称作原沙箱拒绝仍生效。不是凭进程名/path单独授权，也不允许其他进程、库或通用JIT。缺少签名blob/匹配失败就保留原拒绝；不会自动降级成宽松模式。

## 验证与镜像

新编译原security/mac_file.c对象并实际替换唯一link输入，原文件与原配方固定保存。生产身份函数与实际MAC分派经ASan/UBSan覆盖错误身份、vnode、属性失败、路径、签名、flags、offset、保护组合、回调顺序以及其他策略拒绝/保护缩减；反向补丁确认其余MAC源码逐字不变。原GPU/Surface/worker、库预检、PM4范围、根盘原签名和panic回归继续运行。

保留Run200压缩空间、Run36 UEFI/shim/DTB/签名/FAT，UEFI128MiB限制不变；4GiB RAM/1GiB RAM Data/init208、触控/原panic/六行HUD、物理写入OFF和UFS30秒期限/无重试保持。只换boot，根盘和分区不动。

产物：artifacts/current/run203/UniXNU-fairlady-run203-turnip-metal-boot.img。100,229,120字节，SHA256为5269d18d9ed5c835a00b5ad67737faa1ff3f6c648903e27a840ddca99e25c4c7。12个对象实际ARM64重编译/重链，原回归与新增生产MAC/身份正反例、Run36封装/信任/签名、只读压缩表与MMIO指令审计均通过。预链接128,094,208字节，原128MiB限制下仍余6,123,520字节；probe、Turnip、trust与Run202逐字相同。源码归档在out/current/run203/analysis/source-snapshot.tar.gz。主机不执行真实iOS dyld或GPU shader，硬件资格仍待测。

## 屏幕观察

失败后只需完整GPUE＋GPUR，不必等Hello。若仍M6501/E6501，请保留完整错误首因；越过装载后仍按实际新阶段判断，不把op18/0或q0当作成功。最终离屏验收要求M650f/E0/b0/q=N/N且N>0，q在测试结束后不继续增长正常；系统Metal合成与60fps仍需后续独立接入与实测。
