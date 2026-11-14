# Run94：长时采样、I/O首错与RAM Data剩余空间

## 依据与边界

[Run93五图长时补测](run93-precopy-hud.md#长时补测2026-10-29-18411850) 覆盖至706秒。
真实栈证明应用扫描执行者与数据库seeding waiter同时存在，但live64耗尽后路径与ACT停留在
pass111，后续sc增至46944时已经看不到对应新调用。因此不能认定Setup.app阻塞或等待即将完成。

本轮修复这一观测失效，并增加实际剩余空间与fd写入/提交错误证据；**不是已经修复seeding或UI**。
仅源码修改，没有Apple用户态/内核指令二进制patch、空数据库、设置向导完成替身或返回值改写。

## 源码改动

- `LsdActivityTrace.h`：新增默认关闭的 `XNU_FAIRLADY_LSD_LONGRUN`。初始512个路径样本不变，
  前64个live最多每个发布pass一次，之后每四个pass一次，不再耗尽后永久停采。
  同一ACT普通样本仍保留至少四个pass，方便读取四页；计数饱和后仍按节奏采样，不回绕成0。
  cadence以UI worker发布pass为单位，通常一个pass约5秒，并非硬实时定时保证。
- `LsdTrace.h`：保留真实sc/drop和16个hard错误上限，增加最新FS样本pass；摘要显示FSage。
  ACT摘要删去冗余的syscall-stub PC显示以留出age，内部PC仍真实保存，PID/slide/编号/错误/帧数保留。
  年龄单位均为pass，不是秒；没有样本时显示NA，不用0伪装新鲜数据。
- `LsdIoTrace.h`：在既有两个lsd syscall返回hook内观察write/writev/pwrite及nocancel版本、fsync、
  ftruncate、close，以及fcntl的PREALLOCATE/FULLFSYNC/BARRIERFSYNC命令。
  成功只累计实际write字节/调用及sync请求，不读取用户缓冲区；失败保留首错，后续首个指定hard
  错误可提升优先级，最多捕获两个实际调用线程栈。高频重复错误只计数，不再copyin/绘屏。
  fd没有被解析成文件名，IOERR不能单独证明错误来自Data卷；不观察其他进程或内存映射的所有写回。
- 新 `LsdStorageProbe.c/.h`：一个独立内核线程每30秒尝试只读查询 `/private/var` 的真实VFS属性。
  仅Data初始化stage4后查询；以同版RAM seed的UUID严格核对挂载，检查属性支持位及乘法范围，
  记录total/free/available KiB及只读标志。失败或未支持显示space=NA，不把错误当作空间为0。
  vnode iocount持有至查询结束并归还。查询不调用write/sync/设置属性，不持绘屏锁或进程锁。
  若VFS后端阻塞，phase与旧样本age可见，但不会把绘屏或原进程probe锁在该查询里。
- `UiProcessProbe.c`：只在显式LONGRUN配置启动上述独立worker，原LS/IN采样与引用生命周期不变。
  BSD VFS实现独立编译，未将BSD和Mach私有头/不同类型定义强行混进同一翻译单元。
- `BootProgress.c`：14行不增加，将原IN三行换成VAR空间、I/O状态、IN身份一行。
  原LS三行、ACT三行、显示两行、初始Data完成行保留；异常/panic优先级、复制门及无变化不重画不变。

VAR的available是文件系统属性，不是针对mobile用户的完整quota验证。I/O首错和VAR空间须结合看；
没有捕获错误也不等于所有文件系统/权限/提交操作健康。仍不宣称SMP资格或诊断零开销。

## 构建与离线验收

Run93控制台为基底，应用 `patches/run94/console.patch`，冻结本轮编译源和头文件。
只替换BootProgress.o、UiProcessProbe.o，增加LsdStorageProbe.o；复用修正后的IOUserClient.cpo。
新VFS对象使用已保留的BSD编译配方，避免Mach私有clock/copyinstr及libsa类型冲突；没有修改SDK
或屏蔽类型错误。继承BSD配方的重复头路径/缺失可选头目录提示等warning保留在日志，编译与链接成功。

- ASan/UBSan直接执行本轮冻结源：live64后继续采样至pass1600、四页保持、FS/ACT age、
  计数饱和与pass回绕、原64次模式兼容、真实fd I/O错误及最多两个首错栈、参数/保存寄存器不变。
- VFS实际查询逻辑测试：Data未就绪、UUID不符、属性不支持、VFS错误、容量异常、空间为0、
  只读卷、vnode释放、启动失败和重复启动。阻塞getattr期间1000次前端读均返回缓存并显示age，
  没有触发新的VFS调用；不伪造后端成功。
- 实际HUD：1216/960/360宽、14行边界、首帧前可见、VAR一行、静默行抑制、copy/overlay门、
  fault/panic冻结；复用的三个实际RPC dispatch尾部仍保持Unsupported/过滤拒绝/成功原值。
- 原LS/IN及SB/BB/RB角色probe回归通过。源内核与最终prelink MMU-off实际指令对齐通过。
- 最终Android容器/FAT独立回读：正确Shim/UEFI/DTB及trust/seed/ADT/config与Run93逐字节相同。
  预链接28项原始组件、早期安全初始化器和原始可执行摘要不变。
  所有复用链接输入及冻结源哈希核对，显示archive除UiProcessProbe.o外成员逐字节不变且无重复对象。

源内核SHA256：`06092b411c0f157d946c2184927cd08f4a1c6096ef5becd65f21d71b2a34343f`。
预链接SHA256：`1020876631ee485de31a3267cde07b5eb27ae054b5980d402b0b84dba430bf05`。
报告在 `out/current/run94/analysis/`；复跑入口见 `patches/run94/README.md`。
预链接五项资格仍为false，尚未实机测试，不宣称数据提交完成或出现非空白首帧。

## 产物与测试

```text
artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img
83,378,176 bytes
SHA256 2d5a2216835cb97e4b84b80f2bd9da0b9bb97df0ddac60303597983895e62394
```

继续用 `artifacts/current/run92/unixnu-root-21H461.img`，SHA256
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。
已经刷入它时无需再刷unixnu。本轮未操作手机，也未重建根盘/seed/trust/身份/UEFI。
512MiB owned RAM、32MiB RAM Data、重启丢失、无SEP、原签名/根卷校验及真实Sandbox边界均不变。

仅用户手动临时启动，仓库根目录运行：

```sh
fastboot boot artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img
```

屏幕顶部须是 `RUN94 / 21H461`。优先拍完整HUD，特别是：

1. `VAR ... f=... a=.../...K ro=... age=...`：剩余free、available与total均为KiB。
   `space=NA/e!=0` 表示未获得可信结果；不是Data已满。`s=2/3`长期不退且age增长表示查询未完成，
   `s=4`仅表示worker本次尝试结束，仍须看e和是否有可信空间数值。
2. `IOERR ... sc=... fd=... e=...`：原始errno，28=ENOSPC、5=EIO、30=EROFS、13=EACCES。
   没有错误时 `IO w/bytes/sync/fail` 只表示已观察的真实lsd fd调用，bytes为十六进制。
3. `LS ... live=... FSage=...`：live应能超过64；高FSage说明这条路径不是当前操作。
   `ACT #... at=... age=...` 同理，只有同generation的b0/b4/b8/b12才拼栈。

不必密集拍照或为重拍而重启。出现IOERR、VAR空间趋零、panic/EXIT或copy变化时直接拍；
若无这些变化，到live超过64后补一张完整HUD，必要时录20–30秒以收齐同一ACT四页。
Data行 `W=OFF` 仅指物理持久写入关闭，RAM文件系统内真实写入计数增长是正常的。
