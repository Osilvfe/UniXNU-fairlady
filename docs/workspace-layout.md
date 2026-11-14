# 工作区整理、保留输入与历史恢复

2026-11-08：Run196持续GPU扫描输出候选；`patches/run196`源码/测试，`out/current/run196`构建/报告/归档，`artifacts/current/run196`测试boot。Run195实机64帧/704band证据追加，原boot/冻结源码/归档不改；未操作手机、根盘或分区。

2026-11-08：Run195修正系统Surface的映射/pin/cache/只读共享PA合同；`patches/run195`源码/测试，`out/current/run195`构建/报告/归档，`artifacts/current/run195`测试boot。Run194实测失败证据/照片追加，原发布物保持。未操作手机或分区，不清理无关文件。

2026-11-08：Run194接入真实系统帧GPU扫描输出试跑。`patches/run194`为源码/测试，`out/current/run194`为实际构建/报告/归档，`artifacts/current/run194`为测试boot。只重编译原显示归档转发成员，原Legacy对象/绑定保留；Run193实测照片/证据追加，原编译源/boot/归档不覆盖。不操作手机/分区，不清理无关目录。

2026-11-08：Run193为GPU纹理/Alpha合成待测版，`patches/run193`含源码/回归/固定Mesa引用，`out/current/run193`含构建/报告/归档，`artifacts/current/run193`含测试boot。Run192实测证据/照片追加到原目录，原boot/冻结源码/归档不覆盖。未操作手机或分区。

2026-11-08：Run192为资源/VM阶段待测版。源码/回归在`patches/run192`，构建/报告/源码归档在`out/current/run192`，测试boot在`artifacts/current/run192`；保留Run191实测镜像、冻结源码和原归档。新增四资源驻留、大BO和只读CPU映射，不清理旧发布物、不改手机根盘/分区。见`docs/history/run192-resource-vm.md`。

整理日期：2026-10-29。仅处理本项目旧构建及父目录中明确属于 UniXNU 的产物；
不操作手机，不修改其他项目仓库或 Downloads 中的照片/视频，不提交或重置 Git 工作树。

## 当前候选补充（2026-11-04）

2026-11-07：Run191为当前可变布局与类型化渲染实测基线，源码/测试在patches/run191，构建/报告/原归档在out/current/run191，镜像在artifacts/current/run191。23:16照片L4/4、R12/12、g42/68/42、v20/8、ok1/e0/u48/0和四色格，4布局/8程序/12帧48新IB/实际pitch/offset与释放闭环通过；最大硬件导入73页，129页仅主机测试。本次证据和照片晚于原归档，原boot/冻结编译源码/归档及Run190基线不覆盖，不动根盘/分区或清理发布物；尚非系统GPU合成或长期稳定资格。

2026-11-07：Run190为当前持久GPU命令实测基线，源码/测试在patches/run190，构建/报告/归档在out/current/run190，镜像在artifacts/current/run190。21:06照片g10/20/10、b8/8、v8/1、ok1/e0及4/3/2/1色带，稳定GPU地址命令复用/设备完成/像素/释放通过。实测boot/native原字节恢复并独立校验，重复链接只差N_OSO对象时间戳，原件与对照保留在analysis目录；原Run189及更早发布物不改，不清理根盘/分区。归档在本次实测后创建，包含照片和证据；尚非通用BO/系统GPU合成或长期稳定资格。

2026-11-07：Run189为当前命令资源/多IB批次实测基线，源码/测试在patches/run189，构建/报告/原归档在out/current/run189，镜像在artifacts/current/run189。20:43照片b8/8、q20/10/10、v8/1、ok1及4/3/2/1色带，8批20个IB/10份资源生命周期与完整分区验收通过。实测证据和备份照片晚于原归档；原Run189及Run188 boot/冻结编译源码/归档保持，不改根盘/分区或清理旧发布物。尚非系统GPU合成或长期稳定证明。

2026-11-07：Run188为当前IB/可见测试实测基线，19:16照片b8/8、v8/1、n16/16、i2/8、ok1、u21/0及四块可见。源码/测试在patches/run188，构建/报告/原归档在out/current/run188，镜像在artifacts/current/run188；实测证据与备份照片晚于原归档，原boot/编译源码/归档不覆盖。尚非系统GPU合成/长期稳定，原Run186基线和Run187失败记录保留，不改根盘/分区或清理旧发布物。

2026-11-07：Run187发布时为待测IB提交版（后续首IB空闲检查e212失败），源码/测试在patches/run187，构建/报告/源码归档在out/current/run187，镜像在artifacts/current/run187。一次合并规范用户PM4、45词内存IB取指、设备fence与共享面可见呈现；本地验收通过，硬件待测。只换boot，不覆盖Run186实测发布物/源码/归档，不改根盘或分区。

2026-11-07：Run186为当前可见测试实测基线，源码/测试在patches/run186，构建/报告/源码归档在out/current/run186，镜像在artifacts/current/run186。18:03照片确认GPU完成像素经CPU复制显示四块测试带、v8/1；系统显示当时未交接，尚非系统GPU合成。实测证据与照片晚于原源码归档，原Run186及Run185的boot/编译源码/归档不覆盖，不清理历史发布物。

当前实测基线Run185通过IOSurface导入/GPU直接共享页检查/释放关闭（n16/16、i2/8、ok1、u21/0），源码/报告在out/current/run185，镜像在artifacts/current/run185；原发布物保留，下一阶段转呈现链，尚非系统GPU合成或UFS/长期稳定资格。Run184/183失败记录及Run181私有BO基线均保留。当前入口以current-boot.md为准，下表旧轮次仅作历史。
Run153同一s26/W后再次900e，无CP完成证明；本轮继续核对原厂及13T的内存/启动合同。
原发布物不覆盖；本地构建/回归不是实机资格，根盘等保持不变。见history/run154-bootstrap-va.md。

最新实测Run149＋21H461已越过START，s26/W后报告再次崩溃，无CP完成证明。
Run148非安全kind4已过，secure kind5/1007被正确拒绝。
Run149显式AQE-off并保留SQE/AQE0硬件微码基址，作为SQE/CP-only隔离验证，不伪造保护内存；此版不再建议无改动反复测试。
这仍不是Metal/Turnip用户态或Hello加速，完整限制见gpu-start-audit.md。
只换boot，正确Run36链、4GiB/1GiB RAM Data、208项var、物理盘写入OFF、资格false不变。
Run149历史构建/报告在out/current/run149，镜像在artifacts/current/run149，源码快照在analysis。
本轮未交付草稿在out/build-attempts/run144-initial；旧发布镜像/快照不覆盖。
67项原始dump仅存out/crash/run143-20261104-1857/recovered，不纳入源码快照；
只有大小/hash/熵/完成保存先于复位的校验报告入快照。不操作手机，不清理其他项目数据。

Run145本次尝试没有取得新dump；out/crash/run145-20261104-2046仅保留失败连接目录，
不能当作已采集。用户要求不再采集900e，已停止。

## 本次结果

- 清理 354 个预列路径，文件系统回收稳定后空闲空间增加约 **52.91 GiB**；即时统计与稳定后统计
  都保存在 `cleanup-result.json`，不把重复/共享文件的逻辑大小冒充实际释放空间。
- 整理 65 份历史文档、177 个补丁/脚本/说明条目；停用、替代、撤回项均保留索引和原内容。
- 旧整轮构建目录与父目录散放的旧 boot 已清空，只保留指定基准、当前候选和固定固件输入。
- 删除后七项实际编译、内核链接、全部当前离线回归与 boot/root 回读再次通过；SDK/源引用无断链，
  已发布镜像哈希不变，未操作手机。

## 保留策略

1. **唯一实测基准为 Run90＋20H392**，保留 boot、匹配根盘、manifest 和原始 RAM seed。
   不称它为已进入 UI 的“成功基线”；现有根盘文件也不是手机运行后持久 Data 的备份。
2. **Run110＋21H461 为当前待测候选，Run109为单点实测对照，Run108为触控实测前驱，Run107为按键实测对照、Run106为Hello反馈对照、Run105为持续显示对照、Run104为首帧实测组合**，Run92保留同版根盘/共用输入，Run93保留实测对照和必要源码输入。
   Run93已实测HUD/Data初始化与lsd活动，Run94新增长时/空间诊断待实测；均不替代唯一回归基准。
   Run94保留为Run95必需冻结诊断前驱；Run95已实测4 GiB RAM/1 GiB可写Data，仍无首帧。
   Run96转查SB/BB/RB等待栈，保留Run95容量与初始seed；未新增实测基准。
   Run99已越过CD/PD旧等待，Run100确认SB等待ChronoServices，Run101跟进SB/CH/LA；根盘/容量不变。
   Run101已取得三组同步等待，Run102直接增加Mach2接收PID/名称；不新增服务禁用或用户态指令修复。
   Run102后期e5暴露接收阶段盲区，Run103复用原生reply关联并增加SwapEnd阶段观察；原GOP后端/IOUserClient不变。
   Run103实测SW5全零；Run104沿同版上游做两项RAM服务隔离对照，整个显示archive与Run103逐字节相同。
   10月31日Run104视频确认非空白密码页及后续成功blank；Run105补上游三项防闲置熄屏偏好，用户反馈持续显示。
   Run106补上游受限RAM状态接口并缩HUD为4行，用户反馈Hello、输入无响应及动画卡；不据此认定真实密码、SEP或完整运行资格。
   Run107补原生HID/15T实体键并停旧采样，仍四行；实机报告增长，用户反馈能触发部分关机页，触控/GPU未启用。
   Run108接入S3910触控启动/原生触点，按实际DTB修正SID3 GPIO9/L4B_E0供电；SE DMA试验，GPI未实现。
   GPU取得A840v2/Gen8.2.1及明确固件目标，未启用加速。旧发布快照不改写，失败草稿另存analysis/draft1。
   Run108实测触控0xfe、n1可能为空释放，另报panic正文未显示；Run109修v1协商读长、f/n/e及panic原因优先，仍四行HUD。
   Run109已实测真实单点后停轮询；Run110改为限速恢复并补SB退出原因，不把GPU适配混入本轮，旧快照不覆盖。
   保留Run104发布物及原快照，不重建覆盖或据此清理Run90；不自动清理仍在依赖链中的构建输入。
   不同版本boot/root不能混搭，同版Run110沿用Run92根盘不重复保存。
3. **Run36 仅作固件输入**，固定 Shim/UEFI/DTB/封装模板；不再散放为第三个回归版本。
4. **只保留一套共享构建支持**，集中 SDK、1009 个复用链接输入、补充对象/库、Entry.o、
   原验证运行时和冻结配方；不为保住几个对象而保留几十套整轮构建。
5. 历史文档、补丁、失败方案、上游对照源码、构建参数/日志先归档，不因不再采用而删除。
   大体积旧 boot、FAT、重复根窗口、旧 kernel/预链接、重复下载分块和旧构建副本才是清理对象。
6. 保留已经校验的原始 Apple dmg、kernelcache/trust、用户目录工具链和既有 owner key。
   私钥目录单独移入 `out/private/owner-policy/`，不把私钥文件纳入历史源文件归档。

## 新目录

另按用户要求创建兄弟源码目录`../NativeUfs-fairlady/`、`../NativeAdreno-fairlady/`，
未移动本表中现有构建输入、改Run109或初始化/推送Git；见[组件来源、测试与发布阻塞项](component-repositories.md)。

| 目录 | 内容 |
| --- | --- |
| `artifacts/baseline/run90/` | 唯一实测回归组合，哈希不变 |
| `artifacts/current/run95/` | 当前内存扩展候选，扩容已实测，仍无首帧 |
| `artifacts/current/run96/` | 上轮显示服务实测与视频证据，仍无首帧 |
| `artifacts/current/run97/` | 已分析视频，profiled等NEHelper，仍无首帧 |
| `artifacts/current/run98/` | 已实测，configd等待gethostuuid，仍无首帧 |
| `artifacts/current/run99/` | 已实测越过CD/PD旧等待，仍无首帧 |
| `artifacts/current/run100/` | 已实测SB等待ChronoServices，BB/LS主线程RunLoop，仍无首帧 |
| `artifacts/current/run101/` | 已实测MC/ActivityKit/CoreDuetContext同步等待，仍无首帧 |
| `artifacts/current/run102/` | 已实测，后期Mach2接收阶段查询受限，仍无首帧 |
| `artifacts/current/run103/` | 已实测原生reply关联，SW5全零，无首帧 |
| `artifacts/current/run104/` | 首帧实测，非空白锁屏后成功blank；发布物保留 |
| `artifacts/current/run105/` | 防闲置熄屏偏好，用户反馈画面持续显示；保留对照 |
| `artifacts/current/run106/` | 上游受限RAM状态适配、4行HUD；用户反馈Hello，无输入响应、动画卡 |
| `artifacts/current/run107/` | HID/实体键实测对照；报告增长、用户反馈部分关机页，发布物/快照不变 |
| `artifacts/current/run108/` | 触控0xfe实测前驱，另报panic正文未显示；原发布物/快照不变 |
| `artifacts/current/run109/` | 实测真实单点后因损坏包停轮询，持续触控未通过；原发布物/快照不变 |
| `artifacts/current/run110/` | 当前触控限速恢复候选，离线通过、实机待测；GPU不接入 |
| `artifacts/current/run94/` | 冻结诊断前驱，未实测 |
| `artifacts/current/run93/` | 上轮实测对照，仍无首帧 |
| `artifacts/current/run92/` | 同版根盘、上轮对照和共用构建输入，哈希不变 |
| `artifacts/firmware/` | Run36 固定打包输入 |
| `docs/history/` | 全部历史逐轮记录和清理前交接页；旧路径作为历史事实保留 |
| `patches/run95/` | 当前4 GiB RAM/1 GiB稀疏Data、构建/验证 |
| `patches/run96/` | 上轮SB/BB/RB同代等待栈、视频转录/符号化 |
| `patches/run97/` | SB/PD/CF双uid同代等待栈、视频转录/符号化 |
| `patches/run98/` | PD/NE/CD源码探针及视频转录/符号化 |
| `patches/run99/` | ADT平台UUID输入源码补丁、视频转录/符号化 |
| `patches/run100/` | SB/BB/LS同代采样及实机视频转录 |
| `patches/run101/` | ChronoServices等待链源码及实机视频转录 |
| `patches/run102/` | Mach2接收者源码补丁和ADB实机视频证据 |
| `patches/run103/` | 当前原生reply/SwapEnd源码补丁、构建/验证 |
| `patches/run104/` | 两项RAM服务隔离、首次非空白UI和成功blank证据 |
| `patches/run105/` | 仅三项上游防闲置熄屏偏好，208项源码数据及构建/验证 |
| `patches/run106/` | 固定上游状态源码/许可证、RAM门控、4行HUD、同版ABI及验收 |
| `patches/run107/` | 原生HID ABI、SPMI v8实体键、停旧采样、DTB事实及构建/验证 |
| `patches/run108/` | S3910/Canoe供电与触点、A840核查、只读Android采集及构建/验证 |
| `patches/run94/` | 长时采样、空间/错误诊断前驱 |
| `patches/run93/` | 上轮HUD/RPC修正、实机转录与符号化 |
| `patches/run92/` | 同版基础、共用构建/验证入口 |
| `patches/archive/` | 原 Run37–90 补丁/脚本/测试/README，包括停用和失败项 |
| `patches/catalog.json` | 逐文件类型/轮次状态、字节数与 SHA256 |
| `out/current/run92/{build,prelink,image,analysis}/` | 当前工作集 |
| `out/current/run93/{build,prelink,image,analysis}/` | 上轮必要输入与实机照片；仅抽取main/symbols的同版符号缓存 |
| `out/current/run94/{build,prelink,image,analysis}/` | 当前增量构建、冻结诊断源及报告，不复制整套XNU或根盘 |
| `out/current/run95/{build,prelink,image,analysis}/` | 扩容seed/控制台增量及验证；1 GiB原始seed是宿主稀疏文件，不复制根盘/SDK |
| `out/current/run96/{build,prelink,image,analysis}/` | 只新增控制台/probe与链接产物，复用现有seed/SDK/根盘 |
| `out/current/run97/{build,prelink,image,analysis}/` | 服务端采样增量；不重复创建1 GiB原始seed/根盘/SDK |
| `out/current/run98/{build,prelink,image,analysis}/` | NetworkExtension服务链采样增量，复用前驱输入 |
| `out/current/run99/{build,prelink,image,analysis}/` | UUID输入修复；生成器/打包器冻结在build/fairlady/adt，复用其余输入 |
| `out/current/run100/{build,prelink,image,analysis}/` | 保留UUID的显示/LS采样增量，不新增根盘/SDK |
| `out/current/run101/{build,prelink,image,analysis}/` | ChronoServices等待链采样增量，不新增根盘/SDK |
| `out/current/run102/{build,prelink,image,analysis}/` | Mach2接收者采样增量，不新增根盘/SDK |
| `out/current/run103/{before,build,prelink,image,analysis}/` | 修改前冻结源、四对象增量及原生分派/引用/封装验收，不新增根盘/SDK |
| `out/current/run104/{build,prelink,image,analysis}/` | 207项initial-var、两对象增量、首帧及blank视频证据，不重做发布快照 |
| `out/current/run105/{build,prelink,image,analysis}/` | 208项initial-var、两对象增量及新源码/配方/依据快照，不重复根盘/SDK |
| `out/current/run106/{build,prelink,image,analysis}/` | 三对象增量、同版原查询验证及4行HUD/状态报告；不重复根盘/SDK |
| `out/current/run107/{build,prelink,image,analysis}/` | 四对象增量、原生HID预链接/ABI、SPMI事实与源码归档，不重复根盘/SDK |
| `out/current/run108/{build,prelink,image,analysis}/` | 五对象增量、触控/原生ABI、GPU vendor依据及源码归档，不重复根盘/SDK |
| `out/current/run109/{build,prelink,image,analysis}/` | 五对象增量、严格v1尾部/损坏包模型、panic framebuffer验收与源码归档，不重复根盘/SDK |
| `out/current/run110/{build,prelink,image,analysis}/` | 五对象增量、500包真实timer恢复模型与SB退出原因验收，不重复根盘/SDK |
| `out/build-support/xnu-sdk/` | 单套头文件、XNU 源树、平台和链接对象；不是额外 boot 基线 |
| `out/build-support/feeds/` | SDK refer 指向的七组原始源文件；从已校验归档恢复，不恢复旧构建 |
| `out/build-support/overrides/` | 仅保留当前链接实际需要的 Run74/80/81/86 补充对象或库 |
| `out/build-support/run92/` | 当前源码种子、归档库种子、Entry.o、冻结环境/命令/filelist |
| `out/ipsw/21H461/` | 已完成且固定摘要的原始输入；重复 `.ranges` 分块删除 |
| `out/inputs/21H461/` | 原 Run91 的 BuildManifest、trust 和用户态报告；重复 SystemOS 解包缓存删除 |
| `out/private/owner-policy/` | 原有 owner key，不新建密钥、不打印其内容 |
| `archive/evidence/runN/` | 历史 analysis/prelink/image 顶层小型报告、日志与照片 |
| `archive/maintenance/` | 原始源文件归档、迁移映射、保留哈希和删除清单 |

`out/reference-zbitmap/` 是为只读分析 21H461 的 ZBM 压缩 symbols 新增的宿主解码工具，
不进入 boot/root；来源、固定 revision、解码后页面哈希验证见 Run93 记录。

`out/linux-controller/`、`out/linux-toolchain/`、`out/user-tools/` 保持稳定路径，避免改动第三方
源码或用户工具链。`artifacts/`、`out/`、`archive/` 都是本机产物/证据，不纳入 Git。
共享 `scripts/` 中受 wrapper 引用的历史兼容工具保留原路径，分类见其 README。

## 历史保存的范围

`archive/maintenance/historical-sources-and-evidence.tar.gz` 在删除前生成并回读验证，
保存 779,528 个源码/证据条目。重复内容在 tar 内用硬链接去重；归档前路径以本工作区为根，
例如 `UniXNU-fairlady/patches/run54/...`，不是移动后的路径。

- 包括旧构建树内的源文件、原始补丁、配置、日志、文本清单、报告和原本的源文件归档。
- 包括本机有修改的旧 controller 副本的实际源文件；没有把它们当“可重新下载”而直接抛弃。
- 不保存每套 `.git`、大体积生成内核/FAT/旧 boot/根窗口、编译对象和私钥文件。
- 必需的二进制链接对象另按真实链接清单保存并逐项验哈希；不能只备份 .patch 就清空 SDK。
- 原始 Downloads 照片/视频没有移动或删除。旧文档里的实验结论保留，不伪造后来通过的状态。

`snapshot.json` 给出每个归档条目的原始路径、大小、哈希或符号链接，及未收入归档的生成物清单；
`retained-sha256.json` 列出保留产物、链接对象、原始 Apple 输入和密钥的校验摘要，不含私钥内容。
`cleanup-plan.json` 是预先列明的可删路径，实际删除结果和空间变化写入 `cleanup-result.json`。

恢复历史源码时使用**全新隔离目录**，不要覆盖当前工作树，也不要直接重放旧危险构建器：

```sh
mkdir -p /tmp/fairlady-history-20261029
tar --no-same-owner --no-same-permissions -xzf archive/maintenance/historical-sources-and-evidence.tar.gz -C /tmp/fairlady-history-20261029
```

由于归档存在跨目录硬链接，完整恢复比随意挑选单个成员更可靠。它是源文件/证据备份，
不是保留所有历史生成物的完整运行快照；被删的实验镜像需要对应输入重新构建。

## 构建路径兼容，而非保留旧构建目录

`archive/maintenance/layout.json` 记录清理前绝对目录到新目录的映射。
`scripts/fairlady_layout.py` 对冻结命令、环境、filelist 和旧哈希清单按边界解析路径，
不批量改写不可变的历史报告，也不留下几十个 `out/run*-build` 兼容符号链接。

Run92 的源码构建入口已改为调用 `scripts/replay-fairlady-build.py`，从集中保存的当前源种子、
七项编译配方及真实链接输入重放，不再依赖 Run78/82/87/89/90 的整套历史构建目录。
初始 var/seed 生成器、owner policy、匹配用户态构建/校验也已接入新路径。
共享 SDK 中的绝对符号链接已重新指向保留位置，当前发布的镜像字节没有因路径整理而重建。
删除后另检查了 SDK 的间接 `refer/` 引用，将 AvailabilityVersions、IOStorageFamily、corecrypto、
libdispatch、libplatform、libpthread、原始 XNU 源文件从校验过的归档恢复到共享 feeds，
并移除两个指向已删除内核的旧输出链接。恢复条目与哈希在 `restored-source-feeds.json`，
不依赖重新下载，不用保留旧构建树来掩盖断链。

构建仍依赖本机保存的 Apple 输入、SDK/对象、controller 与用户工具链，不把整理误称为
从零可移植构建。现有输出拒绝覆盖；后续新轮次应单独设置输出，不修改已发布候选。
历史专用测试所需生成物已清理，不能把它们的缺失当作当前测试通过或回归。

## 验证与删除顺序

```sh
python scripts/test-fairlady-layout.py
python scripts/test-fairlady-matched-userland.py
python patches/run92/test.py
python patches/run92/verify.py
python scripts/check-workspace-inputs.py
```

删除前必须完成：

- 当前 source/复用对象的哈希、190 槽 UFS 绑定与实际 ARM64 写入拒绝检查。
- 当前 boot/FAT 独立回读、正确固件链、匹配 root 全量摘要/逐块哈希与签名策略。
- 初始 var、原生17 MIG、实际 console/HUD/panic 的 ASan/UBSan 回归。
- 在临时目录实际编译 kern_exec、ipc、MIG、IOUserClient、UFS、Native17Wire、console，
  并从迁移后的保留输入实际链接一份临时内核；不覆盖发布产物，完成后删除临时输出。
- 保留基准、当前 boot/root、固件输入、原始 dmg 和全部必需对象的摘要保持不变。

`organize-workspace.py prepare` 是本次已执行的一次性迁移，已有 layout 时拒绝重复操作；
`prune` 只有在归档摘要、保留输入和迁移后验证报告全部就绪后才执行预列出的删除。
清理后还需再次验证实际编译/链接，防止旧目录的存在掩盖漏保留的依赖。

正常卸载、任意断电一致性、LS seeding 完成和图形首帧仍未实测；本次没有新增运行资格。
