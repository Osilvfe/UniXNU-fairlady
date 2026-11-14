# Run183：把真实 IOSurface 接入受控 GPU 2D

2026-11-07。Run181已经实测真实用户进程IOKit、两块BO交替8轮绘制/回读、释放/关闭，并由用户确认较慢后仍发生CPU显示交接。
Run182只做持久引用准备，没有boot；本版把剩余导入/映射/同步/用户测试一起接通，不再发布逐探针镜像。

## 实现边界

沿用13T `NativeAdrenoMemory.cpp::importTask` 的调用者页面导入合同，不依赖猜测IOSurface C++内核vtable，也不是跨进程按surfaceID导入。
真实用户C程序通过原21H461 CF/IOSurface框架创建surface，验证32x32、BGRA、128字节行距、4字节元素和16KiB分配大小，再把本进程的地址交给有界FGPU_IMPORT。
内核要求当前非kernel task、persistent可写descriptor、prepare成功、四页真实物理段、36位输出和kernel DRAM范围；只读pin失败直接拒绝，不放宽权限或回退短寿命引用。
导入权限仍由已固定签名/root/原PID/uniqueid/执行vnode的FairladyGpu2D客户端控制。程序仅增加IOSurfaceRootUserClient这一原服务的精确entitlement；其他系统服务继续走原策略。

四个用户物理页逐页写入当前live页表，最后第五页映射独立内核fence，保留原TBU隔离、上下文/上层图验收、双CB/ASID TLB同步和不可变首错。原私有BO路径保留，不把外部页面套进连续池的物理加法。
目标只写首4KiB，12KiB用户后缀按导入时真实快照检查；内核fence/保护区另查，绝不把用户后部当作memptrs。原固定30/17词RAW白名单不变，没有任意PM4入口。
DMA前后通过真实物理页的kernel别名执行CIVAC/DSB；验证cache属性，保留CPU原默认cache模式，不调用pmap_set_cache_attributes。四页维护期间固定CPU；拒绝非默认cache/非DRAM范围，避免在NC/device页面上进行错误维护。
prepare/complete不被当作GPU同步替代。在途/未知完成不解除固定；已完成后先撤映射并同步两个context，再complete/release。失败时descriptor和页引用由内核静态槽位保留，不因进程退出而丢失。

## 真实用户测试流程

1. 原8轮私有BO填充/读回原样保留并释放，避免新路径掩盖旧路径退化。
2. 实际IOSurfaceCreate两张小型线性BGRA surface，在CPU锁内只写初始哨兵，再解锁并导入各自页面。
3. 八轮交替映射/填充，每轮由GPU写不同非零颜色并写独立设备fence；不由CPU补结果。
4. 每轮先IOSurfaceLock直接读共享surface：1024个目标像素及3072个未触碰字检查；之后才调用FGPU_READ交叉验证，不能用回读复制伪装成共享页写入。
5. 两张surface解除GPU映射、释放pin并CFRelease，Finish核对总计16/16和surface8/8，最后关闭IOKit。

这是IOSurface资源导入/直接GPU写入测试，不是已经接通CoreAnimation呈现、Metal、shader/3D或Hello GPU加速；本版不发布假的AGXAccelerator/MetalPlugin，保留原CPU显示。

## 本地验证

- 全部生产对象ARM64编译、真实内核重链、原Apple组件预链接与独立Run36拆包通过。
- 生产导入/缓存/VM/填充/用户核心与真实C程序的ASan/UBSan模型通过；Apple CF/IOSurface、IOKit与GPU在宿主为模型，不宣称已实机运行这些新步骤。
- 模型有分离的CPU缓存/GPU设备视图，并由真实页表遍历处理非连续页，实际执行原PM4解析；跳过cache维护、损坏像素/保护区、丢/错fence、缺ACK等均不成功。
- 原BO/VM/RAW/PM4、真实VmPort上下文图/TBU/双TLB和busy/失败隔离回归通过；unknown DMA/pin/complete错误不提前释放页面。
- 原21H461 CF和IOSurface实际export trie逐符号验收，相关subcache UUID和CodeDirectory页面哈希通过；ZBM只在宿主解码，不进入boot。
- 新GmuMemory实际指令中STR+DSB不使用r31源；新导入对象的CTR_EL0、DC CIVAC与DSB实际编码已确认。
- ADT、RAM Data seed和配置与Run181逐字节相同；原Apple信任条目/原模块保持，只替换新探针确切CDHash。所有复用链接输入哈希保持。

报告在 `out/current/run183/analysis/{surface-tests,production-store-audit,target-framework-symbols,source-build,verification}.json`。
正确Run36固件链、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控与六行HUD保持；panic控制台与Run178只有版本标签变化，原panic根因仍未确认。

## 镜像与实测观察

镜像：`artifacts/current/run183/UniXNU-fairlady-run183-iosurface-import-boot.img`。
90,644,480字节；SHA256 `65910f3cf3b9ac0044e877d4bc7a7cd86d2b76f69bd4db738fa7f9627c65182c`。
只换boot，沿用原21H461根盘/unixnu分区，不重新刷Data或调整分区。实机尚待验收。

成功行：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
`i=2/8`只证明内核记录的导入/填充；必须同时有`ok=1 u=21/0`才说明用户直接检查、释放、关闭均完成。
u12创建surface，13布局/初始锁，14持久导入，15GPU绘制，16CPU锁，17直接像素/保护区，18交叉回读，19释放，20Finish，21关闭；非零尾码是该步骤的错误。
若失败只需完整GPUUSR一行或照片，无需密集拍照，不以这次是否马上显示Hello代替导入验收。

新签名探针CDHash `b0a1a4b8a30e1d7c12adde151fb9a7c7b0c5678d`，明确CS_ADHOC/4KiB SHA256/无CMS。
旧Run181 boot、源码归档、Run182源码准备与历史补丁均保留，不覆盖基线。
