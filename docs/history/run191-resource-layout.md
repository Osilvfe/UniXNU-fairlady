# Run191：可变BO／Surface布局与类型化用户渲染接口

## 23:16实机结果：布局、二维绘制与用户接口通过

照片alive0x3d（61秒）：`GPUUSR L=4/4 R=12/12 g=42/68/42 v=20/8 ok=1 p=0 e=0 u=48/0`，四块2×2四色格及颜色轮换符合预期。4种布局创建/释放、8个不可变程序0/1/0复用、12帧48个新IB、真实pitch/XY/offset、全部像素/前缀/行padding/尾部guard/设备fence、分段读回/实际像素呈现及关闭通过；最大实测导入为256×256、299,008字节、73页。129页边界仍只有主机回归，不列为硬件通过。

证据`patches/run191/hardware-20261107-2316.json`，原图备份`out/current/run191/analysis/run191-20261107-2316.jpg`，SHA256 `e4e1ee5bc3406b1cae78d9bf6e0d671faae93ed7182f979a8006b8b18c9ff85e`。
当时原系统copy0/ffffffff、retire0，未捕获CPU显示交接；v20/8的8是测试图块CPU呈现次数，不是系统合成器GPU帧数。不能据61秒照片认定显示回归、交接后补绘、长期稳定或UFS故障解决。
本轮实测闭环已通过，不要求重复同一探针。原boot、冻结编译源码及源码归档SHA256 `c4c979f0b916fd6c5c2ec93800373e052d642a9fb008b7cfc59edfe72a023399`保持；归档早于本次实测，证据另存，不覆盖归档。

## 镜像与一次验收

- `artifacts/current/run191/UniXNU-fairlady-run191-resource-layout-boot.img`。
- 90,669,056字节，SHA256 `31f7b909f089f51af744bc321db72d3acf0312b8da4d977d2bb6404ac8fa6c69`。
- **只换boot**；根盘、unixnu分区、苹果用户态文件不动。正确Run36 UEFI/header/shim/DTB/signature/FAT、4GiB/1GiB RAM Data、init208、物理写入OFF、原CPU显示/触控/六行HUD/panic和UFS30秒读期限保持。
- 成功末行：`GPUUSR L=4/4 R=12/12 g=42/68/42 v=20/<正数> ok=1 p=0 e=0 u=48/0`。
- `L`为新布局资源创建/释放，`R`为新矩形绘制/显式WAIT；`g`为全部GPU命令发布/完整验收IB/释放。原16轮fill/read、两个旧surface及8批20个IB保留作对照，新路径增加4份资源、8份程序、12帧48个IB；总计42份命令、68个IB、20次GPU像素快照。
- 屏幕四个图块全部改为**2×2四色格**，每块颜色轮换，不再是4/3/2条色带。图块来自实际GPU资源按真实width/height/pitch/offset采样的像素，再经CPU复制，不由CPU生成颜色。
- 只需一张完整HUD与四色格的照片；无需等Hello、密集拍照或重测Run190。失败保留完整L/R/g/e/z/u。u39能力、40创建/导入/初始锁、41布局查询、42程序创建、43提交、44WAIT、45共享页或分段读回、46呈现、47释放、48最终关闭完成。
- e240–245分别为新渲染前置、RAW/ACK、idle、fence、像素/保护区/命令完整性、健康；e246为WAIT复核，247为读回，248为呈现快照。原e230命令页完整性和旧e/z诊断仍保持。

**上述四种布局、二维pitch/XY/offset与类型化用户接口已实机通过**。原Run191及Run190实测boot/native/冻结源码/归档保持；最大129页、系统GPU合成、长期稳定等范围仍不认定通过。

## 本轮实现的真实变化

Run190仍固定32×32、16KiB、线性像素分区。本轮FGPU ABI9增加可复用布局、能力与资源查询、BO分配/用户页导入、不可变矩形程序、render、显式wait、4KiB分段读回、呈现和释放接口；真实IOUserClient selector13–22与签名用户程序全部接入，不只增加结构或注册空壳加速器。

`FgpuLayout`记录width/height/rowBytes/format/offset/bytes；只支持线性BGRA8888原始32位像素。宽高1–256，rowBytes为64字节倍数且不小于width×4、上限2048，offset为64字节倍数、上限4096，分配大小4KiB对齐并至少保留4KiB尾部保护区。拒绝所有溢出、越界、不匹配格式/大小/保留位、非法用户地址和错误句柄。

BO沿用原64KiB内核物理池，用户可见分配上限60KiB（包含保护区），另有独立4KiB设备fence；最大有效载荷因此不超过56KiB且仍共享原有限池，不宣称任意大BO。外部Surface分配上限528,384字节（512KiB＋4KiB保护页），最多129个真实非连续数据/保护页，另加独立内核fence页。所有页都先prepare/pin、检查物理范围/唯一性/cache属性，逐页维护cache；只映射原下半区串行VM槽并同步/审计两个context。原上半区映射、电源、SID、安全窗口、固件和AP ring模式不改。

用户提交有界矩形描述而不是任意PM4/物理地址。每份程序包含1–4个不重叠且完整覆盖目标逻辑像素的矩形；空洞、重叠及越界被拒绝。内核生成原45词模板/36词主体，将rowBytes编码到`RB_A2D_DEST_BUFFER_PITCH`、实际XY编码到`GRAS_A2D_DEST_TL/BR`，目标重定位包含offset；源自固定Mesa A8XX描述，pitch为字节数右移6，XY为X[13:0]/Y[29:16]，目标64字节对齐。

命令仍创建时一次发布到Run190原持久GPU槽，上传描述随后被用户程序实际覆盖。各资源两份不同颜色程序交替执行0/1/0：全部矩形颜色每帧变化，再复用第一份程序，防止用旧像素或只执行最后一个IB误判成功。父流继续使用15/19/23/27词、独立设备fence及原HWSCHED RAW控制权。

## 用户态实际验收的四种布局

| 类型 | 宽×高 | rowBytes | offset | 分配字节 |
| --- | --- | --- | --- | --- |
| 内核BO | 64×48 | 256 | 0 | 16,384 |
| 内核BO，带前缀/行padding | 96×40 | 448 | 256 | 24,576 |
| 真实IOSurface | 192×96 | 768 | 0 | 151,552 |
| 真实IOSurface，带行padding | 256×256 | 1152 | 0 | 299,008 |

逐个创建/查询准确布局、生成两份程序、三轮绘制/WAIT、读完所有4KiB分段并核对每个像素/前缀/行padding/尾部保护区，surface额外经真实IOSurfaceLock直接检查共享页；随后取实际像素快照、释放程序/资源并关闭。GPU fence保持私有，不能由用户共享页伪造；所有短读输出的未使用部分清零，不泄露内核数据。

显式WAIT之前禁止读/呈现/重用/释放和销毁引用中的程序。未知DMA或失败WAIT保留程序、BO、页pin/映射及首错；不重试、取消、复位或放宽原隔离。close可以清理无引用资源，仍保守拒绝未显式WAIT的资源。所有提交保持串行，多个资源并不意味着并发队列或同时映射到不同IOVA。

## 本地验证与边界

- `python patches/run191/build.py`完成8个实际ARM64对象、生产core/后端/真实C探针的ASan/UBSan回归、真实重链/prelink与独立Run36拆包；原Apple信任模块及条目仅替换精确探针CDHash。
- 新回归覆盖尺寸/pitch/offset/format/长度溢出、矩形重叠/空洞/保留位、跨session/旧句柄、上传覆盖后程序复用、实际GPU命令字节不变、WAIT幂等/引用中销毁、短读补零和越界读拒绝。
- 真实模拟页表走73页与最大129个非连续页及独立fence，覆盖首/中/末页prepare失败、双context审计与cache视图；漏首象限但父fence成功、像素/保护区/命令损坏、缺fence/ACK、不返回与WAIT后验失败均保留资源，不复位。
- 原导入/BO/持久IB/显示交接补绘/panic/UFS全部回归保留，六行HUD实际生产格式化在80列内。
- `python patches/run191/audit.py`验证47个实际MMIO STR→DSB关键对无零寄存器、导入cache指令、1932份源码/57份冻结patch/1025份复用链接输入哈希，以及控制台除RUN标签外与Run190逐字节相同。
- `analysis/layout-register-reference.json`记录固定A8xx XML的pitch/XY/base合同及SHA256；`analysis/resource-layout-preview-strip.png`已目视核对四色格，但只是主机模型输出，**不是实机截图**。
- 归档`python patches/run191/snapshot.py`逐字节回读且拒绝覆盖；原Run190基线SHA256不变。

这些是**有界、类型化、可变布局的2D渲染接口**，仍仅授权原固定签名探针；不是NativeAdreno ABI2、Turnip/Metal/shader/3D、通用异步客户端、多任务清理或系统合成器GPU加速。呈现仍是CPU复制和受控缩略图，不是零拷贝/直接扫描输出。后续仍需更大的可分配BO/通用VM地址空间、匹配A840v2的用户态驱动及系统渲染接入；本轮不以扩大固定池或空壳Metal插件冒充这些缺口已解决。长期稳定、交接后补绘及UFS故障解决均未取得新的硬件资格。
