# Run186：GPU产物到可见测试带

## 输入与范围

Run185实机已通过真实IOSurface导入、八轮GPU写入/直接共享页和保护区检查、交叉回读、释放与关闭；原八轮私有BO测试也通过。保留该boot、冻结源码与原归档，不再制作导入诊断版。

Run186新增一次可见闭环：**GPU写真实IOSurface → 已完成像素的内核自有快照 → 原CPU显示链复制到屏幕**。
这是有明确CPU复制边界的测试呈现，不是零拷贝、直接GPU扫描输出、Metal/3D或Hello/CoreAnimation的GPU合成。Run186的交接前可见测试已实机通过，后续交接补绘及系统GPU合成尚未验收。

## 18:03实机结果

照片alive=0x47（71秒）：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 v=8/1 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
四块蓝/浅蓝/棕/深蓝实际可见，证明GPU写真实IOSurface、完成像素快照、CPU复制到屏幕的闭环通过；两张surface、16轮填充/回读、8次快照接收及释放/关闭通过。
当时原系统显示`copy=0/ffffffff retire=0`，尚未发生系统显示交接；ffffffff是尚无复制结果的初值，不能判作复制错误。照片未验收交接后补绘、长期稳定、UFS超时修复或Metal/3D/Hello GPU加速。
证据`patches/run186/hardware-20261107-1803.json`，原图备份`out/current/run186/analysis/run186-20261107-1803.jpg`。Run186保留为可见测试基线，不再重复同一色块探针。
原发布boot/编译源码/源码归档不覆盖；原归档6017文件、SHA256 `149c677024f4a5ed9b4d1d93e28e5a7cb108c830bab4d269c257ac06be7b2026`生成于这张实测前，保留原字节。

## 测试镜像

- `artifacts/current/run186/UniXNU-fairlady-run186-gpu-visible-boot.img`
- 大小：90,644,480字节。
- SHA256：`ae29034364c9c64b52cbd208ea90d6c83984f71a8f0261579e738f3239b10500`。
- **只换boot**；原21H461根盘/unixnu分区、正确Run36 UEFI、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控及六行HUD保持。
- UFS保留Run185的30秒只读期限和原失败隔离，不增加重试/复位；尚未证明UFS硬件故障已消失。原panic捕获/重绘保持，不恢复Run179画布。

## 屏幕验收

1. 在屏幕约六成高度、HUD下方，水平居中出现四个128×128色块；1216×2640时起点为x340/y1584，总宽536、间隔8。
2. 最终从左至右为蓝、浅蓝、棕、深蓝，对应GPU结果`ff13579b`、`ffabcdef`、`ff674521`、`ff112233`。前四轮的颜色可能先短暂出现。
3. 完整末行应包含`GPUUSR s=5/0 c=1 n=16/16 i=2/8 v=8/<正数> ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
4. `v`前项为接收的GPU完成快照数，后项为实际CPU呈现次数；交接前可绘制，原合成器复制完成后会补绘。空闲且内容未变时不反复画整条带，不要求后项每秒增长。
5. 只需一张包含色块和完整HUD的全屏照片；若失败保留完整GPUUSR，`u=30/<状态>`表示本次呈现提交失败。无需密集拍照或等待Hello才能验收测试带。

`v=8/0`只能说明快照收齐、尚未成功画到目标帧缓冲；`v=8/<正数>`仍需照片确认实际可见，不能只凭计数宣称硬件显示通过。

## 源码修改

- `GpuUserWire.h`将受控ABI升为4，增加selector7/`FgpuPresent`；既有结构大小不变，不开放任意PM4、物理地址或系统全局授权。
- `GpuUserCore.h`要求导入对象仍有效、当前session持有、读回已完成、精确且未重复的fence；八次按序提交后才允许导入测试Finish。参数错误/Busy不毒化session。
- `GmuBoot.cpp`确认真实导入视图、设备完成与cache/保护区记录，将1024个实际像素交给呈现后端；不在呈现器伪造GPU填色。
- `GpuPresentCore.h`用固定约20KiB存储接收四张32×32快照。先在scratch中完整验证像素，再事务发布；拒绝乱序/过期/重复提交，不等待锁。用户释放surface后显示只读取内核自有快照。
- `GpuPresent.cpp`提供有界复制和计数入口，按4倍放大显示；验证布局、pitch、对齐和帧缓冲尺寸，不改色块之外的像素或padding。
- `visible-overlay.patch`只在原BootProgress扫描输出保护区内接入弱回调和重试标记；既有scanout完成钩子负责交接后重绘，panic优先且逐行检查，原panic实现不改。
- `gpu-probe.c`保留16轮GPU填充/回读和8轮surface直接检查，并在每次surface完成后提交一次实际快照。`GpuStart.cpp`只在原末行增加`v`，不增加HUD行或滚屏。

本轮重编8个对象：GmuMemory、GmuBoot、GpuUser、GpuStart、GpuProbeLaunch、GpuTaskImport、GpuPresent和BootProgress。精确复用Run185的Mach/IOKit策略对象、UFS库和其余链接输入；这些策略通过动态身份查询匹配本轮新签名探针，并未嵌入旧CDHash。只替换原信任表中探针对应项，苹果原条目不变。

`mach-trap-gate.patch`、`surface-traps.patch`、`RootCommands.h`等保留为继承来源，不表示本轮重新扩大授权或重做UFS修改。正确Run36拼接链单独拆包比对，链接filelist与Run185逐字节相同。

## 本地验证与归档

- `python patches/run186/build.py`：探针真实签名、8对象ARM64编译、全部定向回归、内核重链/prelink、正确Run36拆包校验通过。
- ASan/UBSan执行实际呈现core、实际BootProgress C与实际呈现后端联测：坏末像素不发布、顺序/fence/句柄拒绝、Busy、边界/padding保护、空闲跳过、交接补绘、panic排除及surface释放后呈现通过。
- 原完整GPU/双context/非连续页/cache/fence/端口授权/11类创建与锁失败、UFS延迟读取/超时隔离回归通过；原21H461框架导出和签名页审计通过。
- 实际ARM64指令和生产链接输入另存`out/current/run186/analysis/instruction-audit.json`；原panic控制台去除本轮精确overlay补丁后与Run185一致（仅版本标签不同）。
- 主机模型预览`out/current/run186/analysis/present-preview-strip.png`已目视检查四块颜色及间隔；**不是硬件截图**。
- 冻结源码及复用输入哈希记录在`source-build.json`、`source-freeze.json`和`reused-link-inputs.json`。源码归档由`python patches/run186/snapshot.py`生成并逐字节回读；不会覆盖Run185原归档。

后续系统加速仍需匹配的用户渲染接口、surface尺寸/格式扩展、合成器路由和A840 shader/3D支持；本版不伪造AGXAccelerator或Metal插件使系统错误选路。
