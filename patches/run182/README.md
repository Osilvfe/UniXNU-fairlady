# Run182 源码准备：持久调用者页面导入

本目录没有发布boot，也未接入Run181。用户态有界GPU 2D实测基线仍为Run181；本轮不是新的诊断镜像。

参考13T `Adreno830/NativeAdrenoMemory.cpp::importRange/importTask` 的持久VM引用机制，新增 `GpuTaskImport.{h,cpp}`：

- 仅允许当前非kernel task；固定16KiB/四个4KiB页和已验收的36位物理输出，拒绝越界、溢出、非对齐和其他页宽。
- 要求 `kIOMemoryPersistent|kIODirectionInOut|kIOMemoryMapperNone`；不降级为短寿命引用，也不把只读页面降级成可写导入。
- prepare后按四个真实physical segment核对长度、对齐、物理界限与重复页；保留非连续页面，不假设物理连续。
- bind失败正常complete/release；在途引用存在时禁止complete/unpin；完成不确定或complete失败时保留descriptor和隔离状态，不伪报已回收。
- 状态由未来有界session槽位持有、在同一串行锁下调用；映射撤销及双context TLB同步完成后才能Retire，不能只因用户进程退出就解除固定。

验证：`python patches/run182/test.py`。生产实现的宿主ASan/UBSan否定用例和实际21H461 ARM64内核对象编译通过，记录在 `out/current/run182/analysis/import-preparation.json`。
继承构建配方时清除所有旧 `-MF` 后只写本轮依赖文件，避免改写已发布轮次的分析收据。
宿主fixture在测试结束时显式销毁模拟隔离descriptor，只清理mock，不代表生产代码会在未知DMA时释放。

尚缺：SMMU非连续页映射、真实cache维护、私有fence页与目标surface分离、IOKit/用户IOSurface测试及呈现接口。
没有把R32_UINT小块填充说成通用Metal/3D；没有改Run181 boot、根盘或已通过的GPU路径。
详见 `docs/gpu-iosurface-next.md`。
