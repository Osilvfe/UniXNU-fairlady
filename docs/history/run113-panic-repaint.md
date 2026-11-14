# Run113：panic 先捕获再重绘，避免只留三色条

更新：2026-10-31。源内核重链接、离线模型与容器验收通过，实机待测；未操作手机、未刷写。

## Run111 实机反馈

用户照片`/home/osilvfe/Downloads/2026-10-31-20-17-30-177.jpg`（3,673,011 bytes，SHA256
`39a48084316c2a81cbbffb68a050adc2848d751f1c8966be61b44518dba3b7a6`）顺时针旋转90度后：

```text
OnePlus 15T / X（此行之后被截断）
（下一行只剩字形顶部像素）
RUN111 RAM=4096/4096M DATA=4/0 init=208 W=OFF GPU A840 need-fw fw=0/4
AKS RAM on=1 o=94 q7/17/35=97/576/18 last=8 rc=e00002c7
```

即：三色条完整，标题只画到第16个字符左右，`caller`/`FORMAT`/`MESSAGE` 全无。
此时 Hello 与状态栏仍在，说明 panic 发生在 SpringBoard 运行之后。

解读边界：

- 三色条完整说明 `panic_open()` 已进入，且 `framebuffer`/`width`/`height`/`stride` 当时有效。
- 标题中途停止说明后续绘制没有落到屏幕：可能是绘制被中断、framebuffer 映射在
  显示驱动接管后被缩小，或面板/DPU 停止刷新后只剩某一帧。
- 既有证据无法区分以上三种；本轮不再猜根因，改为让 panic 输出在任何一种情况下都能收敛到完整文本。

## 改动

### 先捕获、再绘制、持续重绘

1. panic 期间文本先写入 4 KiB 静态缓冲（`panic_report`），捕获模式只推进行列、不碰像素。
2. 捕获到`FORMAT (before printf)`原始原因后立刻 `panic_paint()` 一次，保持 Run109
   “格式化前就能看到原因”的性质：即使 `vsnprintf` 卡住，屏幕上也已有 caller、fb 与原始格式串。
3. 报告生成完毕后再整屏按缓冲重绘；随后进入 halt 循环，每约 1 秒重绘一次。
   面板若只刷新若干帧，也能在后续刷新中补全全部文本；重复绘制不再清屏，只重写字形。
4. `boot_progress_panic`报告里新增一行 `fb=VA/PA WxH s Pitch`：下一次照片即可看出
   控制台的 framebuffer 基址/几何是否被显示驱动改过。

### 进度标记放在已证明可写的区域

三色条区域本轮已确认可写，因此把标记画在条带内部而不是屏幕底部：

- 条带内 12 个小格，每完成一次重绘点亮一格（上限 12，循环）。
- 条带最右 24×12 白色方块表示“这一遍画到了报告末尾”。

若下一张照片只有格子没有白块，说明重绘中途停止；若白块出现而文本仍不全，说明
文本区域确实有写不进去的部分，而不是渲染没跑完。

### 保持不变

四行 HUD、触控参数（含 Run112 的 `c/x/y` 触点计数）、GPU `need-fw` 预检、
正确 Run36 固件、29 个原版组件与 codeless 驱动、按键/显示/keystore 归档、
21H461 根盘、4 GiB owned RAM/1 GiB RAM Data、cpus=1、init208 均未改。

## 验收

- 宿主 ASan/UBSan：panic 在 `vsnprintf` 进入时屏幕上已有标题、caller、fb 与原始格式串；
  底部原像素未被整屏清除；报告完整（含`HALTED: no software reboot`）；
  `panic_paint_pass` 自增、重绘不改变已画字形、条带标记与完成块位置正确。
- 超长 panic 文本仍产生`[details shortened]`，总行数不超过屏幕行数。
- 触控、GPU、HID ABI、早期对齐、Run36 容器、FAT 回读、源码差异检查与 Run112 相同并通过。
- 五项预链接资格仍 false，`hardware_tested=false`；本轮不声称 panic 根因已修复。

## 镜像与观察点

```text
artifacts/current/run113/UniXNU-fairlady-run113-panic-repaint-boot.img
90,333,184 bytes
SHA256 1d51b0a6434a43fc21c7cb7b24414b581ff06a5fde25425c0b7862fefbfb4e9b
```

源码内核 `6ff82514d47c416a9740aa5c78b8893e9629fc5c7e11086428eccb63845513fc`；
预链接同值。**无需重刷 unixnu**，仍用 Run92 根盘
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。

```sh
fastboot boot artifacts/current/run113/UniXNU-fairlady-run113-panic-repaint-boot.img
```

正常启动时先看 RUN113 与 TOUCH 行：轻点/滑动应让 `c` 增长并带 `x/y`；
`e` 增长后 `n/f/c` 应继续增长；GPU 行仍是 `need-fw fw=0/4`。

若再次 panic，请等 10 秒以上再拍一张：

- 标题、caller、`fb=`、`FORMAT`、`MESSAGE` 是否齐全；
- 条带里点亮了几格，最右白色方块是否出现；
- `fb=` 行的 VA/PA 与尺寸是否与 HUD 一致（`1260x2300 s1260` 之类）。

照片里的这四项即可区分“画不完”“写不进”“面板不刷新”。无需强制复现 panic。

## 实机结果：panic 已完整渲染，并抓到根因

Run113 实机照片`/home/osilvfe/Downloads/2026-10-31-21-45-27-351.jpg`
（3,797,501 bytes，SHA256 `fa516d44a7b18b87ca2c4962472a288f8cb8f08184b53e99fdb1e5d12efd40d5`）
确认本版修复有效：标题、caller、`fb=`、FORMAT、MESSAGE、全部诊断行、`HALTED` 与嵌套
`NESTED PANIC: first message preserved` 都渲染出来了，三色条内可见进度格与最右白块。
**“只画三色条”问题关闭。**

同一次 panic 记录的关键行：

```text
caller 0xfffffff00c063728
fb=fffffff115a3f000/fc800000 1216x2640 s1216
UFS ROOT FAILURE: root window read failed
stage=media publication result=e00002c2
CMD n=433890 type=01 op=28 lun=00 ocs=0f rsp=00000000 scsi=ffff power=33
QUEUE rsr=1 ahit=0 polls=28 dbSeen=1 isSeen=0 isBefore=400 contiguous=22000
FAULT global=0->0 syn=0 cb=400->400 syn=74003f far=bee7f67eff99 id2=0...
DISPLAY s=10 open=8/8 rc=0 copy=371/0
SW5 c/l/d/e=372/372/371/371 rc=0/0 V=372/372 why=0
UFS failures=1 reads=433882
reason=0 options=0
```

## 结论：UFS 命令超时被误报成 `kIOReturnBadArgument`

- `result=e00002c2`是`kIOReturnBadArgument`，但`ocs=0f`是发送前的哨兵值，说明该命令
  **没有完成**：`dbSeen=1`表示门铃一直为1，`isSeen=0`表示从未观测到中断。
  `polls=28`后退出即`UfsTransferEnd::Timeout`。
- 控制器因此被永久`poisoned`（`gHost.ready=false`）。**下一次**读在
  `hostRead4k()`开头命中`!gHost.ready`，而该判断与参数校验写在同一行，于是返回
  `kIOReturnBadArgument`，把“控制器超时”伪装成“调用者参数错误”。
- `doAsyncReadWrite()`再用这个`BadArgument`覆盖`gRootDiagnostic.result`，导致
  panic 里第一现场（超时）被冲掉，只剩误导性的`e00002c2`。
- 433,882次读只失败1次，说明这是偶发（门铃未被消费），不是几何/参数错误；
  SMMU`global`与`cb`在本次读前后都未变化，也没有新的`far`，可排除新增SMMU故障。
- `copy=371`、`SW5 V=372/372`说明显示链路与合成一直在跑，与本次panic无关。

## 需要修的源码缺陷（未在本轮改动）

1. `hostRead4k()`/`hostWrite4k()`的`!gHost.ready`必须返回`kIOReturnNotReady`/
   `kIOReturnOffline`，不能与参数校验共用`kIOReturnBadArgument`。
2. `recordTransport()`应保存“首个传输失败”而不被后续调用覆盖；panic行应显示
   `end=Timeout|Fatal`与超时时刻的`UTRLDBR`/`IS`终值（现在是OR累积，无法区分）。
3. 门铃未被消费的超时需要一条受控恢复路径：确认`UTRLDBR`仍为1（控制器未接收，
   DMA未启动）、`IS`无UTP错误位后，做HCE软复位并重试该读；当前设计是永久毒化，
   一次偶发超时就会终止启动。
4. 完成但`OCS!=0`的命令可安全重试（读路径只读），应做有界重试而不是直接毒化。

这些改动都在`NativeUfs-fairlady`，需要重编`native-ufs`归档（`n.a`），
属于源码内核流水线，不在BootProgress增量范围内；下一轮单独执行。
