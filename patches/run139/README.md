# Run139：批量修正HFI协议合同并审查后续启动

## 2026-11-04 15:44实测通过

`s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=60015350 v=110303`。
PERF/BW两个表均已获成功关联ACK，没有再次复位。外层response seq1合法，真正匹配的是嵌入req_hdr。
这不是主动带宽/DVFS、CORE_START、动态服务或GPU渲染成功；单张照片也不证明长期健康。
证据：`patches/run139/hardware-20261104-1544.json`。后继Run140合并HWSCHED队列、实时slice/SQE上下文VRB、
HWSCHED/KPROF及CORE_FW_START，仍不发H2F_START。上文保留发布时目标；原镜像/发布快照不改。


## Run138实测与责任定位

照片 `2026-11-04-15-18-42-367.jpg`：
```text
GMUB s=6/81 fw=100 h=1 ack=0 d=0 e=0 rst=1 at=60015350 v=1030f
```
`1030f`是type1、3word、id15的PERF ACK。Run138把minor7的value-v5四字回复规则错套到
通用请求，因长度门槛误拒绝；这是本地协议实现错误，不是再次遇到旧取指权限故障。
d/e在解码前仍是初值，不能据此宣布PERF返回成功；BW尚未发送。
证据：`patches/run138/hardware-20261104-1518.json`，原镜像/发布快照不覆盖。

## 本轮不是只改一个长度判断

- 新共享 `GmuHfiAck.h`按命令语义解码：通用TABLE/BW/CORE使用word2结果，接受3word，
  若有第4word也检查状态；GET/SET/FEATURE value-v5在minor>4时仍必须4word，不能接受截断回复。
  现代value的正data可合法返回，通用命令非零结果仍拒绝。
- req_hdr两侧都去RECORD位，修正将来录制请求会错误失配的问题；
  type、id、完整嵌入请求头/序号仍严格匹配，不忽略负ACK。
- 不再把任意非ACK当调试消息吞掉。MEM_ALLOC20、counter-register110、PLATFORM_LA200
  及未知请求返回87并安全复位，直接暴露尚未实现的服务，而不是继续等到超时。
- ACK后排空当前MSG/DBG消息，重复ACK、排队fatal及FW/AO故障都不能穿过成功门槛。
  正常故障检查保留最后ACK的at/v，不再覆盖成无意义的AO0。
- 当前boot命令显式仅允许PERF17word/id15、BW160word/id3；
  不会因把CORE/START接到公共发送函数就误启用尚无内存服务/IRQ支撑的路径。
- ASan/UBSan覆盖generic3/4与value-v5/legacy矩阵、真实1030f及fafafafa填充、
  全256个4word对齐环形起点、两条请求环绕、负/短/重复ACK、未知F2H和ACK后错误。
  独立复现Run138照片的81误拒绝，同时保留旧Run137 NO_ENTRY及触控/UFS/panic/PLL/NC回归。

## 后续隐患已一起查清并列出验收边界

匹配厂商Gen8.2.1实际上选 `gen8_hwsched_gpudev`。PERF/BW是普通和HWSCHED共用前缀，
但后续不能照普通Gen8的CORE_START结束就当启动完成。
本轮增加同revision的HWSCHED源码证据、可执行 `future-start-audit.py`及
`docs/gpu-start-audit.md`，核对：
HWSCHED/KPROF/START顺序、动态内存/计数器/平台请求、slice相关VRB上下文大小、
GPU MMU与共享内存、GMU接管RBBM IRQ、实际带宽投票、ZAP认证与BCL时序、休眠/恢复生命周期。

特别纠正一个过度推断：厂商冷启动没有RSCC唤醒调用，只有记录过sleep后才执行wakeup；
不能把A740的RSC/PDC初始化当通用补丁。当前保持冷启动、低功耗/暖启动关闭。
以上是源码证实的风险和缺口，并非都已实现或保证覆盖一切硬件问题。
先落实内存服务/VRB/异步HFI和GPU MMU，再合并HWSCHED启动验收，避免逐屏发现同一类协议遗漏。

## 镜像与观察

```text
artifacts/current/run139/UniXNU-fairlady-run139-hfi-protocol-boot.img
90,513,408 bytes
SHA256 294d420b1429d6aa2f63aca11ff5001ae141c5400f10eb568551e1fbe2b30ed9
```
只换boot，不重刷21H461根盘。成功看：
```text
GPU A840 gmu-hfi-protocol fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=60015350 v=10303
```
通用4word成功ACK也合法，最后v可能10403；验收核心是s8/0、ack2、d/e0、rst0。
s6为PERF、s7为BW，87表示未服务请求，84为固件错误，77为FW/AO故障。
无需长等或视频，拍完整六行HUD即可；不增加调试行。

正确Run36 shim/UEFI/DTB、4GiB/1GiB RAM Data、cpus=1、208项var、
物理盘写入OFF、AP00/数据NX及167数据/138指令ECATS保持；Hello/触控/CPU绘制路径不改。
仍不是完整HWSCHED/GX/CP/GPU渲染，无真实SEP/数据加密、运行资格false。
完整源码relink/prelink，无二进制指令patch；未操作手机，当前实机待测。

```sh
python3 patches/run139/build.py
TMPDIR="$PWD/out" python3 patches/run139/test.py
TMPDIR="$PWD/out" python3 patches/run139/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run139/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run139/build/fairlady/kernel/kernel.macho --report out/current/run139/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run139/prelink/kernel.prelinked.macho --report out/current/run139/analysis/early-prelink-alignment.json
python3 patches/run139/verify.py
python3 patches/run139/snapshot.py
```
日志在out/。未发布首构建保存在 `out/build-attempts/run139-initial/`，
其ACK后故障检查会覆盖at/v，已修正后重建，不是待测产物。
完整历史：`docs/history/run139-hfi-protocol.md`。
