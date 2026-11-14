# Run199：真实 Turnip／Metal 离屏渲染候选

## 18:15实测与报告缺口

照片确认`GPUD n637 ms10/348 t0/5/4 r1/3 w0 h0`、copy637/0、retire636，旧系统Surface扫描输出正常；没有GPUR，**未取得Turnip／Metal资格**。证据`patches/run199/hardware-20261108-1815.json`晚于冻结归档，原发布镜像／源码归档不变。

源码核对发现：扫描输出启用后，HUD只在Native结束Note存在时合并GPUR，否则提前返回GPUD，隐藏Native方法调用／首错和用户态阶段；结束Note本身又依赖测试返回后重新打开Native连接。旧FGPU的FINISH即使在Metal返回失败后也能执行。因此照片不能证明Metal成功，也不能证明测试从未执行；后续应保证早期失败和连接失败无需结束Note仍可见，不能继续用GPUD替代渲染验收。

## 内核文件体积分解

按实际Mach-O段及符号边界测量，单位为十进制字节／MB：预链接内核132,452,352字节，而不是132MB的Darwin指令。OS／SystemOS两份VerifiedRoot manifest分别47,481,664与25,805,344字节，合计73,287,008字节（约55.3%）；这是嵌入内核的签名根盘逐4KiB块SHA256校验表，不是内核代码或RAM Data容量。

GPU用户态压缩addon另占10,394,832字节。可执行段`__TEXT_EXEC`8,437,760、`__KLD`16,384与`__PLK_TEXT_EXEC`20,447,232，合计28,901,376字节，包含内核和预链接驱动；`__PRELINK_TEXT`虽然含text字样，实际权限为只读，不能额外算入可执行段。其余为常量、数据、Mach-O头、链接符号和对齐等。源码内核去debug后99,628,904字节，最终压缩Android boot100,249,600字节，封装口径不同。

与Linux比较应统一压缩／开发配置，并计入Linux侧对应的驱动模块、固件、initramfs与校验数据。本构建偏大的首要原因是打包和校验表设计，不能归因于XNU混合内核结构；也不应为减小体积而直接删除根盘校验。

## 阶段与镜像

本轮从固定源码交叉编译真正的 Mesa Turnip／IR3、metal2vulkan 和 AdrenoMetal bridge。新签名探针调用 Metal runtime 的计算、渲染和导入接口，再增加真实 IOSurface 的 BGRA 绘制及第二次逐像素验收。不再重复色块／扫描输出性能试探，也没有注册空壳 Metal 设备。

镜像：`artifacts/current/run199/UniXNU-fairlady-run199-turnip-metal-boot.img`，只换 boot。原21H461根盘、Run36 shim／UEFI／DTB／签名、4 GiB CPU RAM、1 GiB RAM Data、init208、触控、原 panic、六行 HUD 和物理写入 OFF 不变。UFS30秒绝对读期限、无重试／重置／隔离放宽不变。

已产出100,249,600字节，SHA256 `04c7ccaf80e3076200bd974c4b3e2ff3fe24db98eef7a5fffca966fc3cd9919d`。预链接内核132,452,352字节，小于正确UEFI的134,217,728字节读取限制。11个实际ARM64对象重编译、源码重链／预链接、原回归及28类worker、128 Native BO／嵌套快照ASan/UBSan、独立Run36封装／配置／信任／签名页、冻结源码／复用输入／MMIO屏障审计通过；不是硬件渲染验收。

## 实际后端

- 保留FGPU ABI11，另发 `NativeAdrenoGpuPublished`／`FairladyNativeGpuClient`，仅原固定签名、root、当前任务与执行身份匹配的探针能打开。没有给系统进程、应用或其他IOKit服务扩大权限。
- 接入NativeAdreno ABI2的查询、128 BO、分配／自有任务导入、独立IOVA、CPU map token／lease、队列、元数据、时间戳、提交和等待等所需合同。单活动连接、串行有界完成，使用现有HWSCHED，不套A740／A830的AP ring、coherent、页表切换或重置。
- Native阶段独占原64 MiB低VA图，与旧资源／扫描输出互斥。1 MiB私有命令快照及完成页不向用户映射，用户窗口扣除该部分。实际图变更仍暂停TBU、审计上下图并同步primary／LPAC两个CB，失败保留资源并隔离。
- 顶层及嵌套IB／draw-state递归快照和重定位，约束深度、总字数和自身BO范围；未知包、安全／页表切换／CP初始化和低寄存器写入拒绝，不删除旧FGPU规范命令校验。19词HWSCHED外包、idle和设备私有完成戳后才返回fence；尾部禁用draw-state groups，避免回收快照留下悬空地址。
- 这是**受信开发探针**的有界渲染后端，不是向任意应用开放的PM4安全边界。尚无多进程独立VM、生产级异步调度或系统Metal插件资格。

## 输入与构建

固定UniXNU构建合同／Mesa补丁 `5dc00d201496a1e7a72d1f5db23f041eb94ace1c`；NativeAdreno `6fa7bae2a5b3b523e790eb3e0348af4d98969e4d`；AdrenoMetal `6d7f73437087c57ee54a41adceb1735daaea405e`；Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`；metal2vulkan `963f0e64f103d2e682cd0cc454a8fe50f52c8cbb`。上游原件在`patches/run199/reference/upstream/`，外部源文件／补丁hash在`out/build-support/run199/*-source.json`。

补齐用户目录theos/sdks `0222fd5413cf4b9af096f37b4621afa2688572f7` 的`iPhoneOS16.5.sdk`及Rust1.98.1的`aarch64-apple-ios`标准库；clang24／ld64.lld／Meson／Ninja／LLVM23 assembler，目标普通ARM64／iOS17，未写系统目录。真实Turnip dylib和探针分别4 KiB SHA256 adhoc签名，两个新增owner条目，原苹果信任模块逐字保持；Metal bridge静态链接入探针，RAM addon增加真实dylib。

固定Mesa原表只有`0xffff44050a31`，**不等于本机真实chipid `0x44050a01`**。本轮源码明确新增840v2 ID并保留真实报告值；依据原厂Gen8.2.1继承Gen8.2.0非上下文／保护表、18 MiB GMEM及相同gen80200固件采用A8xx gen2 profile。该候选映射仍须真实shader验收，不冒充Mesa原生已验证本机。首测强制`sysmem,noubwc`，不把UBWC／GMEM优化混进首次编译器接入。

`python patches/run199/build-renderers.py turnip`及`... metal`构建用户态库；`python patches/run199/build.py`重编译／重链／回归／打包／独立验证；`audit.py`审计冻结／指令；`snapshot.py`生成回读校验的源码归档。发布后不覆盖原产物。

大型addon位于只读`__LASTDATA_CONST,__gpuaddon`，不塞在代码前的`__TEXT,__const`，避免把现有触控／静态预链接调用推到ARM64 ±128 MiB分支范围之外；不通过修改正确UEFI、移动既有kext地址或二进制打补丁规避链接错误。

原UEFI仍限制读取128MiB。只打包一份`exec/DumpPanic`探针，两项daemon配置引用同一文件；size／LTO构建只携带上游自测runtime，不带未使用的完整Metal对象ABI模块。源码内核在预链接前仅`strip -S`去除调试元数据，**保留所有非debug本地／全局符号**；独立对比除LINKEDIT／Mach-O头元数据外全部段的地址、权限和原始字节，未剥离内核保存在`build/fairlady/kernel/kernel.unstripped.macho`供panic定位。不是修改指令或提升UEFI上限。

## 屏幕验收

末行`GPUR`替代旧GPU诊断行，仍不超过80列、六行HUD。无需密集拍照。

- `M=6501`：Metal runtime／Turnip device；`6502/6503/6504/6505`：AIR library、1000个计算输出、8×8绘制、64×64 host import。
- `M=6511/6513`：真实IOSurface的device／绘制，GPU完成后Rust及IOSurface lock两侧核对4096像素。
- **目标`M=650f b=0 q=N/N`且N>0**：全套测试返回成功、有真实Native提交／退休。尚未实机确认；q在测试结束后停止增长正常，不能计算FPS。
- 失败拍完整`M/b/op/q`和系统画面；op保留首个失败ABI方法／IOReturn，b可能是拒绝的PM4 header或像素错误。拒绝未知包不等于GPU hang。
- 显示交接后仍保留Metal结果和GPUD摘要。测试图在离屏IOSurface，不承诺屏幕另有色块；系统画面仍使用原合成路径。

## 本地与硬件的区别

本地包含实际ARM64编译／重链、独立Run36拆包／配置／信任和签名页核对、原回归、生产VM的128对象／1025分散RO页／双CB／错误隔离，以及生产嵌套快照、保护包拒绝、循环／容量及准确外包验证。原FGPU C探针的host回归使用Metal边界mock，不宣称主机执行过苹果框架或GPU shader；真正用户态库单独编译进目标产物。

**硬件待测，未完成系统Metal合成，不等于60fps。**离屏验收后再接`IOAcceleratorES`／插件发现、多客户端VM和系统合成器路由，不注册假设备代替缺口。

Run198的16:57照片已确认`GPUD n100 ms10/348 t0/5/4 r1/3 w0 h0`，证据`patches/run198/hardware-20261108-1657.json`追加；这是缓存命中和扫描worker样本，不是UI FPS／shader资格。原Run198源码、boot与冻结归档不变。
