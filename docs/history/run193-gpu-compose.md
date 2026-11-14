# Run193：从填色推进真实GPU纹理与分层Alpha合成

## 后续实测（原发布物不改）

13:07照片alive=0x67（103秒），`C4/4 L7/7 g36/54/36 v24/13 m3 a4 ok1 p0 e0 u57/0`，四块棋盘与逐步增加的橙色透明叠层可见。纹理/裁剪/Alpha/设备fence/guard/释放闭环通过。证据`patches/run193/hardware-20261108-1307.json`晚于冻结归档，原boot/编译源/归档不覆盖。当时系统copy0/ffffffff、retire0，未捕获系统交接或长期稳定；下一步[Run194真实系统帧GPU扫描输出](run194-gpu-scanout.md)，不重复相同图案验收。以下保留原发布记录。

2026-11-08。Run192的12:35照片确认`L4/4 R12/12 g26/44/26 m2 a4 v20/6 ok1 p0 e0 u48/0`：资源阶段通过，最大实测921页Surface；原boot/冻结源码/归档保持。本轮不重新要求同一资源测试照片。

## 实质推进

FGPU ABI11，新增SOURCE_COMMIT=25、COMPOSE=26。两张真实IOSurface上传非均匀、预乘BGRA图案，经原任务导入/cache同步和源面封存后，由GPU通过TPL1_A2D采样，输出到独立、只读用户映射的BO。场景包含完整背景、裁剪源图、不同位置/尺寸/pitch、重复引用同一源面与重叠透明层；不再依靠SOLID_COLOR填充。

A8XX命令使用FMT6_8_8_8_8_UNORM、UNORM8内部格式、SP浮点输出，RB_A2D_PIXEL_CNTL的PIXEL_OP_BLENDING、ONE/ONE_MINUS_SRC_ALPHA用于RGB及Alpha，完整四通道掩码。各层53词IB存入原持久命令页，仍由有界15/19/23/27词HWSCHED父流驱动，显式最终CACHE_CLEAN fence。未改变GMU启动、HFI、SID、ZAP、SMMU所有权、电源或原ring/命令页物理分配。

CPU只上传源面、计算验收参考、读回实际GPU结果及复制显示缩略图，绝不把CPU参考写入目标BO。源数据摘要和保护区在提交前后/WAIT核对；目标全部像素、prefix/行padding/trailing guard与私有fence都验收。UNORM混合每层允许最多1 LSB舍入差，非像素保护区严格相等。失败保留DMA/导入pin/命令引用，不reset或重试。

两个源面仅供本签名拥有者的场景使用；封存是调用合同和变更检测，并不是撤销原IOSurface CPU映射的写权限。源面发生变化即拒绝/隔离，不将摘要宣称为恶意碰撞安全机制。显式WAIT前全部引用保留；WAIT后输出仍依赖源面验收，先释放输出再释放源面，正常close自动按依赖顺序清理。

## 合成测试

- 背景IOSurface：512×384、pitch2048、790528字节，非均匀不透明棋盘纹理。
- 前景IOSurface：320×256、pitch1344、offset256、352256字节，Alpha 0/128/255的预乘彩色纹理。
- 输出BO：512×384、pitch2112、offset256、819200字节，通过真实只读NC用户映射直接检查。
- 4帧依次为完整纹理复制、1/2/3个Alpha覆盖层；共10个新IB，原44个保留。累计36命令发布/54IB/36释放、7资源创建/释放、16个资源render或compose/WAIT、24次实际像素快照、3个BO CPU映射。

成功HUD：`GPUUSR C=4/4 L=7/7 g=36/54/36 v=24/<正数> m=3 a=4 ok=1 p=0 e=0 u=57/0`。
四图块为棋盘底纹上逐渐增加橙色透明叠层，第一块只有底图；不是原纯色色带。只需一张完整HUD和图案。失败保留e/z/u，u52–57分别为分配、源面commit、合成、WAIT、读回/呈现、释放关闭；e250–255为新合成执行故障。

## 参考与本地资格

沿13T参考的Metal→metal2vulkan→Turnip→NativeAdreno ABI2架构分清系统路由与固定功能后端，不搬注册壳来伪造支持。A840v2继续沿原Myron参考的HWSCHED链，参考提交`5bbeb3b8d049a637a595090319835a49e58a8b56`。A8XX纹理/坐标/格式/混合字段来自已固定Mesa`dcc51bad2014f2ed48be75333cd9480f18e8e592`的`tu_clear_blit.cc`、`a6xx.xml`、枚举和事件定义；同版`adreno_common.xml`保存在`patches/run193/reference`，测试核对SHA与字段。

主机执行真实生产C探针、VM/cache/RAW/IB/寄存器路径，独立浮点混合模型与整数参考逐像素比较；覆盖16类场景字段拒绝、未封存/非预乘源面、源/目标别名、命令源区覆盖、去重引用、重复WAIT、释放依赖与close顺序。缺首层/IB/像素/fence/ACK、非返回、源内容/guard变化和目标/命令损坏均保留未知DMA资源。原panic/显示/六行HUD/VM/UFS回归保持。主机模拟不等于手机GPU实测。

## 发布与边界

镜像90,685,440字节，SHA256 `8cb6b6acfc2b50b49d0678763c3069036b6631d66f022582a88e9cea75c06a89`。完整生产路径ASan/UBSan、8对象编译/源码重链、独立Run36拆包及47个STR/DSB审计通过；以下为硬件待测配置，不把主机模型当作手机GPU成功。

只换boot：`artifacts/current/run193/UniXNU-fairlady-run193-gpu-compose-boot.img`。构建/独立验收/指令与源码审计在`out/current/run193/analysis`，源码在`patches/run193`，源码归档保存后逐字节回读。正确Run36头/UEFI/shim/DTB/签名、4GiB/1GiB RAM Data、init208、CPU显示/触控/原panic与物理写入OFF不变，根盘/用户态/分区不动。手机硬件待测。

这是固定功能GPU场景合成的可执行验证，不是Metal/3D、通用异步队列、NativeAdreno ABI2用户态驱动或backboardd/Hello系统GPU合成。仍仅线性BGRA、1:1裁剪/复制/预乘source-over，最多4层；不提供缩放、旋转、UBWC或sRGB混合。最终扫描输出仍CPU复制；系统插件/用户态路由和长期稳定需后续验收，不宣称UFS故障已解决。
