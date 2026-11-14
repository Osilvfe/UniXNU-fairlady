# Run183：真实用户 IOSurface 页面导入测试镜像

基于已实测 Run181；保留 Run182 源码准备与旧快照，不覆盖它们。此次已经完成源码集成、宿主回归、实际ARM64编译/重链和独立镜像拆包，尚待实机验收。

镜像：`artifacts/current/run183/UniXNU-fairlady-run183-iosurface-import-boot.img`。
90,644,480字节；SHA256 `65910f3cf3b9ac0044e877d4bc7a7cd86d2b76f69bd4db738fa7f9627c65182c`。
只换boot，沿用原21H461根盘/unixnu分区、正确Run36 UEFI、4GiB/1GiB RAM Data、init208和物理写入OFF。

## 接通的路径

- `GpuTaskImport.*`：当前非kernel task的persistent可写16KiB内存引用；四个真实物理段、只接受本机36位物理范围，拒绝只读/越界/重复页，不降级成短期UPL。
- `GpuSurfaceCache.h`：四个页面均验证在kernel DRAM和原默认cache属性内，再通过phystokv别名执行CIVAC/DSB；不修改IOSurface的CPU cache属性。四页维护期间固定CPU，原生对象指令已检查。
- `GpuVmSeq.h`、`GmuMemory.*`：四个surface物理页逐个映射，额外第五页是内核自有fence；沿用真实live页表、TBU隔离、双context/ASID TLB同步和失败隔离。不假设用户页物理连续。
- `GpuSurfaceFill.h`、`GmuBoot.cpp`：原受控30/17词A2D填充进入导入页，真实设备fence与用户surface分离；校验目标像素、完整12KiB用户保护区和内核私有区。在途/未知DMA不解除固定、不复位CM3。
- `GpuUser*`：ABI2新增仅固定布局的FGPU_IMPORT；保留原BO接口和精确签名/root/原进程身份的GPU授权，不接受任意PM4或物理地址。
- `gpu-probe.c`：先保留原8轮私有BO测试，再实际调用IOSurfaceCreate创建两张32x32/BGRA/row128/alloc16KiB的surface，导入其自身VA，交替8轮GPU填充；先用IOSurfaceLock直接查共享页面与未触碰区域，再走原回读接口，最后释放/Finish/关闭。

## 观察

末行成功为 `GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
`n`包含原8轮BO与新增8轮surface绘制/回读；`i=2/8`是两个导入与八轮surface填充；`u=21/0`才表示用户直接检查、释放和关闭全部完成。
u12创建surface、13布局/初始锁、14导入、15GPU填充、16CPU锁、17直接像素/保护区、18回读、19释放、20Finish、21关闭。
若失败，只需完整GPUUSR一行，不必反复拍照。尚无Metal/3D/Hello GPU合成，不预期仅因本版就让Hello动画流畅。

## 验证与来源

`python patches/run183/build.py`：完整构建并验证；`python patches/run183/verify.py`：独立拆包复验；`python patches/run183/snapshot.py`：源码归档。
新配方先清除所有历史-MF，再写本轮依赖文件；不改写旧轮次收据。
ASan/UBSan使用生产导入/缓存/VM/填充/用户核心和真实C探针，Apple框架/IOKit/硬件由宿主模型替代；模型分别保存CPU缓存视图和GPU设备视图，故意省略维护会失败，不把模型当成实机。
包含原BO/PM4/VM回归，以及缺像素、损坏像素/保护区、错误/缺失fence、缺ACK、缓存未同步、跨task、短段、只读pin、未知完成和complete失败保留资源等否定用例。
同版原CF/IOSurface实际export trie、subcache UUID与16KiB签名页面逐一核对，不用不含public exports的local symbols表冒充验证。ZBM宿主解码器为既有 `out/reference-zbitmap` revision `c44cdc8a6719f5e6576f854ff93e2e8d2477650e`，未进入镜像。
原Apple信任条目/模块保持，仅替换确切探针CDHash；新授权仅增加IOSurfaceRootUserClient，不添加no-sandbox/platform/get-task-allow。
panic实现与Run178仅RUN183文字不同，旧画布补丁仍撤回；CPU显示/触控未改。详细说明：`docs/history/run183-iosurface-import.md`。
