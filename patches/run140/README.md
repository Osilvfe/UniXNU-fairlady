# Run140：合并HWSCHED控制核前置与三步启动

## 前驱已实机通过

15:44照片确认Run139：
```text
GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=60015350 v=110303
```
PERF和BW均收到成功关联ACK，FW/HFI就绪且没有复位。
最后110303是type1/3word/id3，外层response seq1不需要等于请求seq2；
匹配依据是嵌入的req_hdr，符合厂商CMP_HFI_ACK_HDR。
证据：`patches/run139/hardware-20261104-1544.json`。
这证明被动表下发，不代表活跃带宽/DVFS、完整HWSCHED或GPU渲染。

## 本轮合并的实际初始化

不是新增探针；一次补齐控制核所需的共享内存元数据及三个真实步骤：

1. **对齐实际HWSCHED队列配置。** 共享table210/header17/offset848/3个控制队列不变，
   priority改为匹配`gen8_hwsched_hfi.c::init_queues`的0/0/0。
   Run139的10/10/40来自普通Gen8路径，虽表ACK可用，但不继续混用。
2. **从真实SQE解析上下文大小。** 按厂商先跳过文件首4字节，
   从body word5/6解析0xADDED与表偏移，校验v0.2布局、边界、唯一8.2条目，
   得到基础1276KiB、AQE16KiB。严格拒绝损坏/不支持/重复/越界，不凭gpulist回退猜尺寸。
3. **读实时slice并填VRB。** 两次读取CX寄存器word27887，对齐厂商低4bit掩码，
   要求稳定且1–3个有效slice。按18MiB/3即每slice6MiB计算GMEM，
   v0.2将GMEM加入total，再4KiB对齐。通过NC volatile32写入并回读VRB4/10/11/12：
   CL超时6500ms、total、AQE、GMEM；不清掉size/trace和其他VRB字段。
   所有解析/写回校验在释放CM3前完成，失败88、不发送HFI。
4. **顺序推进真实命令。** PERF/BW通过后，发送HWSCHED feature1、KPROF feature16，
   再CORE_FW_START(handle0)。seq1–5、共五个成功ACK才报告core-ready；
   每阶段负ACK/未知请求/故障均捕获并复位，仍不自动重试。
5. **同时补齐相邻ACK合同。** 现代GET仍必须四字；无返回值FEATURE/SET三字且结果0时，
   对齐厂商清零pending_cmd的处理，不再让下一条FEATURE复踩长度错误。
   负值哨兵即使status0也拒绝；本轮控制命令的任何非零data均拒绝。
   出站RECORD/NOP、无关feature、非零core handle和H2F_START仍禁止。

`GmuContext.h`为生产/测试共用解析与VRB逻辑。读取SQE元数据不是ucode装载或认证。
本轮没有伪造GPU VA、内存分配句柄、counter服务或安全固件应答。
H2F_START会进入动态内存等服务，尚缺GPU MMU/共享分配与异步生命周期，因此明确不盲发。
这是HWSCHED控制核前缀，不是完整调度器运行或GPU boot。

## 本地一次完成的验证

- 真实SQE v0.2/8.2记录，全部14种有效低4bit slice掩码，unaligned输入、截断/重复/溢出/未知版本。
- VRB尺寸/trace门槛、四项写回失败及CM3释放前拒绝；NC仍仅32bit访问。
- 五步完整顺序、三/四字ACK、每个新阶段的负/非零结果、未知F2H、重复/ACK后fault隔离。
- 五条命令在全部256个环形起点运行，包含两字CORE请求的fafafafa填充和队列环绕。
- 同版厂商HWSCHED顺序/队列配置、旧Run138/137复现、触控/UFS/panic/PLL/NC汇编、完整源码relink/prelink、
  Run36 shim/UEFI/DTB、旧发布镜像/快照、catalog及新源码快照回读。

离线通过不替代实机CORE/HWSCHED验收。后续缺口与边界见 `docs/gpu-start-audit.md`。

## 镜像与屏幕

```text
artifacts/current/run140/UniXNU-fairlady-run140-hwsched-core-boot.img
90,513,408 bytes
SHA256 5c51714827dfe1ffea52c9339b7e2d3eb91f5480b39ca848ca24fe9cf5968243
```

只换boot，不重刷21H461根盘。成功：
```text
GPU A840 gmu-core-ready fw=4/4
GMUB s=11/0 fw=100 h=1 ack=5 ctx=<total>/<AQE>/<GMEM> sl=<mask> rst=0
```
ctx单位KiB；若sl=7（3slice），应为19708/16/18432；2slice为13564/16/12288。
不要把示例当已知实机slice数；必须以本轮读取为准。成功行以ctx/sl替代无用at/v，仍六行HUD。

失败仍原d/e/at/v格式：1/88为slice/SQE/VRB准备拒绝（d为细分原因），
6为PERF、7为BW、8为HWSCHED、9为KPROF、10为CORE阶段。
87为未实现F2H服务，84为固件错误，77为FW/AO故障。拍完整六行即可，无需长等或视频。

正确Run36链、4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入OFF、
167页/138可执行页ECATS、AP00/数据NX保持；Hello/触控/CPU显示不改。
BCL、ACD、IFPC/MINBW、暖启动、GPU侧preemption/LPAC/AQE及主动GX/CP仍关闭；
无真实SEP/数据加密，运行资格false，未操作手机。
本轮源码一次完整构建，无未发布重建草稿；日志全部在项目out/。

```sh
python3 patches/run140/build.py
TMPDIR="$PWD/out" python3 patches/run140/test.py
TMPDIR="$PWD/out" python3 patches/run140/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run140/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run140/build/fairlady/kernel/kernel.macho --report out/current/run140/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run140/prelink/kernel.prelinked.macho --report out/current/run140/analysis/early-prelink-alignment.json
python3 patches/run140/verify.py
python3 patches/run140/snapshot.py
```
完整历史：`docs/history/run140-hwsched-core.md`。

## 2026-11-04 16:22 实机结果

照片确认五步 ACK 全通过：`s=11/0 fw=100 h=1 ack=5 ctx=19708/16/18432 sl=7 rst=0`。
实时三 slice、上下文尺寸均吻合；证据 `patches/run140/hardware-20261104-1622.json`。
这是控制核前缀通过，不是 H2F_START、GPU boot 或渲染通过；短时照片不证明长期健康。
原发布镜像和源码快照保持不变。本节更新的是发布后的实测记录。
