# Run200：Native 入口修复与原签名表压缩

18:51实测补充：正确RUN200照片为gpu-user-ready、init208、M6501／E6501、op18/0、q0/0；不是GMU memfail。Metal device仍失败，Note成功不能证明Vulkan设备初始化通过。错误原文采集候选见[Run201](run201-vulkan-device.md)，原发布物不变。

## 发布产物

boot **100,225,024字节**，SHA256 `672b6d03ccea82efa58a489a488b0ea034ad653dd620c9aaa0ac97cf828a8f8c`。预链接内核128,094,208字节，相比Run199的132,452,352字节减少4,358,144字节（约4.16MiB）；正确UEFI的128MiB读取上限还剩6,123,520字节（约5.84MiB），此前只有约1.68MiB。最终boot比Run199小24,576字节（24KiB），不是4.16MiB，因为原本外层已gzip压缩。

14个实际ARM64对象编译／重链、原GPU／Surface／28类worker与新增Native空图／报告／原签名策略解码认证ASan/UBSan、独立Run36封装／ADT／配置／信任／签名和MMIO指令审计通过；实机渲染仍待测。不是剥除未来驱动依赖或取消根盘验证取得的空间。

## 改动

Run199 实测仅 GPUD，无 GPUR。源码发现 `FairladyGpuNativeBegin()` 调用的 `FairladyGpuVmReleased()` 除空图审计外，还要求 generation=4、syncs=8；这是开机早期两 BO 自检的固定结束计数，后续旧 FGPU 资源／合成测试已经多次改图，因此 Native 会在服务打开时被拒绝。

本轮新增严格的 `gpuNativeVmAvailable()`，检查非 Native 活动状态、无毒化、无旧映射／分配／leaf、无资源所有者／引用及 Native page 所有者，并执行实际页表审计。NativeBegin 改用该条件，初始两 BO 自检及 UserInitialize 仍使用原固定计数条件；激活时的 idle／观察／上层表审计、双 CB TLB、HWSCHED、私有 fence、未知 DMA 隔离全部保留。

GPUR 优先于旧 GPUD，用户态6500段报告即使没有结束 Note 仍可见；移除阶段21提前停止轮询，最终成功文件记录650f而不是57；普通运行时 Note 不再覆盖最终测试 marker。没有结果不能判成功，`q=0/0`不能验收渲染。

## 无损缩减

原 OS／SystemOS 两张签名哈希表共73,287,008字节，连续重复摘要编码后68,941,872字节，净减4,345,136字节。原签名头和签名保留，压缩包装不替代密码学验证。NativeUfs 从原头读取容量并选择策略，按有界原尺寸分配存储、还原完整原始 manifest、复制原公钥并只读保护，最后执行原 `vr_open()`。后续逐4KiB块验证、根盘认证摘要和 `vr_view` ABI完全不变。

压缩表示只存在内核只读常量中，不在每次磁盘读取时解码，也不要求修改 UEFI 或根盘。两份原签名表在主机上完整还原、逐字比较、由原 OpenSSL provider 实际验证 RSA3072／SHA256，并检查块篡改、回滚、截断、零／溢出 run、尾随垃圾和签名／表篡改。不会通过删安全策略、驱动或原符号给新增驱动腾空间。

主要收益是预链接内核距正确 UEFI 128MiB 读取上限的空间，而非按4.35MB直接缩减最终 boot：外层 boot 原本已 gzip 压缩，必须分别报告两种尺寸。运行时仍还原完整原表，不宣称取消其内存成本。

## 构建与测试

`python patches/run200/build.py`；复用 Run199 固定的真实 Turnip／Metal 构建，不联网更新第三方源。新增生产 VM 非固定计数测试、早期失败 HUD 及原签名表解码／认证 ASan/UBSan。保留原 GPU／Surface／28种扫描 worker、触控、panic、UFS期限、Run36 封装／签名回归。生产 NativeUfs 仅修改策略大小／还原步骤，不调整读命令、30秒期限或错误隔离。

`artifacts/current/run200/UniXNU-fairlady-run200-turnip-metal-boot.img`，只换 boot；正确 Run36 shim／UEFI／DTB／签名、21H461 根盘、4GiB CPU RAM／1GiB RAM Data、init208、触控、原 panic、六行 HUD、物理写入 OFF 不变。Run199 的镜像、源码和冻结归档不覆盖。

## 实机验收

目标：`GPUR M=650f E=0 b=0 op=…/0 q=N/N r=0`，N>0，表示全部测试返回且有 Native 提交／退休。q 在测试完成后停止正常；不等于 Hello 已用 Metal 合成或60fps。失败只需完整末行，M=6501是device、6502是AIR library、6503是compute、6504是render、6505是host import、6511／6513是真实IOSurface阶段。当前版本硬件待测。
