# Run110：触控损坏包限速恢复，不再永久停轮询

Run109用户确认能单点，之后失效。两张照片中n=f=2736、e=41、corrupt/-74完全相同，
但copy/retire继续从533/532到828/828；用户确认继续触摸也不增长。
与本项目新增的“连续三次0xfe永久停止timer”路径一致，不是仅凭Hello不动推断整机冻结。

## 源码修复

- 仅运行态v1的0xfe保留ready、真实返回-74；累计e与连续计数饱和、不回绕，不生成触点。
- timer对该状态释放确实持有的触点后继续排队，间隔8/16/32/64/128/250ms，每次只读一个包；正常解码帧恢复8ms。
- 不限制终身错误总数，但限制每次工作量和持续错误时的轮询频率；持续失败仍显示recover/-74，不假报成功。
- 其他致命header/长度/坐标/transport错误仍停止，不放宽v2 CRC/重试、初始化错误或SMMU保护。
- 四行HUD不增加常驻行；UI异常行补首个SpringBoard退出st/ns/c，便于区别界面重启，原始值不等于已判定崩溃原因。
- 正确Run36固件、按键/显示/keystore归档、21H461根盘、4 GiB/1 GiB、init208和启动参数不变；GPU不接入。

**修复的是失去后续读包机会的恢复机制，不宣称原始损坏包已消除、持续触控已验收或panic根因已解决。**
不刷触控固件、不重置共享硬件、不自动操作手机。完整证据与测试见[记录](../../docs/history/run110-touch-recovery.md)。

## 构建与验收

```sh
python patches/run110/build.py
python patches/run110/test.py
python patches/run110/hardware-audit.py
python drivers/BootProgress/Test/early-alignment.py out/current/run110/build/fairlady/kernel/kernel.macho --report out/current/run110/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run110/prelink/kernel.prelinked.macho --report out/current/run110/analysis/early-prelink-alignment.json
python patches/run110/verify.py
python patches/run110/snapshot.py
```

构建/快照拒绝覆盖发布物。ASan/UBSan直接执行实际timer函数：连续500个损坏包后仍排队、延迟不超过250ms、
只释放一次已有触点，后续有效触点恢复；坏header仍停止。四种v1尾部、v2/GENI、四行HUD/真实退出原因、panic优先、
最终207槽ABI、早期对齐与固件/容器回读通过。旧通用SMMU fixture冲突不改记为通过。
GPU参考/板级事实证据沿用Run109，四项组件模型已通过，但没有GPU内核或硬件资格。

## 测试

```sh
fastboot boot artifacts/current/run110/UniXNU-fairlady-run110-touch-start-boot.img
```

90,329,088 bytes，SHA256 `4eeb97860c6a5688afa5fc6de83d743cc7cf9335dab8c1b524b2fa95a4476e76`。
**无需重刷unixnu**。轻点/滑动一阵，重点确认发生recover/e增长后f/n还能恢复增加、界面还能响应。
若持续不恢复，拍完整四行即可，无需盲等或密集录像；UI行的SB st/ns/c也保留。
电源页只取消，不实际关机；若自然panic再拍caller/FORMAT/MESSAGE，不专门强制复现。
RAM Data重启丢失，无SEP/密码/加密保护，物理写入关闭，五项预链接资格仍false；本轮实机待测。
