# Run105：三项防闲置熄屏偏好对照

Run104最新视频确认：非空白锁屏之后，后端成功接受blank并填黑，copy/retire=7/7、
sample=B:0/n7、SW5=7/7/7/7、rc0/0、V7/7、why5。why5是合法blank原因，不是错误。
请求blank的上层策略尚未确认；本轮按固定13T上游做最小防闲置熄屏实验，不修改blank处理。

唯一功能变化是在Run104的207项RAM initial-var源码输入后追加
mobile:mobile、0600的com.apple.springboard.plist，得到208项：

```text
/private/var/mobile/Library/Preferences/com.apple.springboard.plist
SBDisableAutoDim = true
SBDontDimOrLockOnAC = true
SBDisableIdleSleep = true
```

不导入上游同函数的watchdog例外、Setup完成标记等其他配置，不伪造解锁、提交或返回值。
两项服务隔离、整个显示archive、14行HUD、正确Run36固件、UUID输入、4 GiB/1 GiB和根盘均保持。
只重编标签和initial-var数据所在的BootProgress.o/kern_exec.o，kern_exec.c本身不变。
initial-var-policy.patch相对固定原205项输入，是205→208完整源码差异；相对Run104只多上述文件。

```sh
python patches/run105/build.py
python patches/run105/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run105/build/fairlady/kernel/kernel.macho --report out/current/run105/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run105/prelink/kernel.prelinked.macho --report out/current/run105/analysis/early-prelink-alignment.json
python patches/run105/verify.py
```

离线验收通过，实机待测；构建器拒绝覆盖发布物。已安装同版21H461根盘时无需重刷unixnu。
先看RUN105、4096/4096M、Data s4/e0/init208/W=OFF；锁屏出现后至少观察60秒是否再次B:0。
偏好初始化通过不证明SpringBoard已采用它们，也不保证Hello。重启换回Run104即可撤销本轮RAM偏好。
来源、镜像哈希、限制与测试指令见[本轮记录](../../docs/history/run105-idle-display.md)。
