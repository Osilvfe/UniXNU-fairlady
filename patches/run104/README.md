# Run104：上游两项服务隔离对照

上游同版Sheng和13T记录了相关同步等待及临时launchd隔离。本轮仅在RAM Data增加
identityservicesd/locationd两个disabled override和空disabled.migrated，不照搬整套lite列表或用户态指令fixup。
这不是已确认根因修复；来源、边界、镜像及观察项见[本轮记录](../../docs/history/run104-service-isolation.md)。

```sh
python patches/run104/build.py
python patches/run104/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run104/build/fairlady/kernel/kernel.macho --report out/current/run104/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run104/prelink/kernel.prelinked.macho --report out/current/run104/analysis/early-prelink-alignment.json
python patches/run104/verify.py
```

policy.py固定原205项输入与两份原任务的哈希/Label/ProgramArguments，再生成207项源码输入。
initial-var-policy.patch相对out/build-support/run92/sources/initial-var/FairladyInitialVarInput.h；
console.patch相对Run103冻结BootProgress.c。策略沿用既有VFS初始化的权限、fsync及逐字节读回。
构建器在缺原任务提取物时从现有21H461原版OS提取，拒绝覆盖已发布内核/boot。

只重编BootProgress.o/kern_exec.o；后者源程序不变，仅编译新的initial-var源码数据。
整个Run103显示archive、14行HUD、SW5与SB/CH/LA探针、正确Run36固件、UUID修复、4 GiB/1 GiB保留。
同版根盘不变，无需重刷unixnu；重启回Run103即可撤销本轮RAM隔离。
init207/s4/e0表示策略文件初始化验证通过，不单独证明launchd已采用策略，更不等于首帧成功。

2026-10-31两段视频已确认Enter Passcode非空白系统画面。
13:49视频进一步拍到成功blank：copy/retire=7/7、sample=B:0/n7、SW5七次成功、why5是接受原因而非错误。
上层blank策略仍未知；后继Run105仅测试上游三项防闲置熄屏偏好，不修改合法blank或解锁。
两份人工转录hardware-20261031-1301.json及hardware-20261031-1349.json、符号化/帧哈希独立保存，
发布源码快照和boot不变；不登记Hello、持续显示、触控或解锁通过。

```sh
python patches/run93/analyze-hardware.py --input patches/run104/hardware-20261031-1301.json
python patches/run93/analyze-hardware.py --input patches/run104/hardware-20261031-1349.json
```
