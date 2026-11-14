# Run138：按Gen8顺序下发PERF/BW表

## 2026-11-04 15:18实测补充

`s=6/81 fw=100 h=1 ack=0 d=0 e=0 rst=1 at=60015350 v=1030f`。
PERF收到type1/3word/id15回复，但本轮把value-v5的四字要求套到通用ACK，误报81。
这是本地协议错误；d/e尚未解析，不能由其初值0断言PERF成功，BW尚未发送。
证据：`patches/run138/hardware-20261104-1518.json`。后继Run139按命令区分ACK布局，
并批量处理RECORD匹配、未服务F2H、排队错误与ACK后故障检查；另有完整后续启动风险审查。
上文保留发布时目标；原镜像和发布快照不改。


## Run137实测结论

14:37照片确认：
```text
GMUM E=3 n=11 pg=167 cb=20 hw=167/167 sid=5 on=1
GMUB s=6/83 fw=100 h=1 ack=1 d=ffffffff e=8 rst=1 at=60015350 v=1040c
```

固件已ready，HFI控制器和精确关联ACK均已通过，Run137的特权映射修复已推进执行。
厂商枚举明确8为GMU_ERROR_NO_ENTRY；minor7回包word2为data、word3为status，原解码没有颠倒。
GET_VALUE GPUCLK返回“无此条目”，但无法仅据此区分不支持该查询与初始化前尚无条目。
最终rst1是收到负ACK后重新复位，不是固件从未运行。证据：`patches/run137/hardware-20261104-1437.json`。

## 本轮实际推进

不换一个探针、不忽略负ACK；删除作为启动验收的GPUCLK查询，直接实施厂商
`gen8_hfi_start`的前两项初始化：GPU_PERF TABLE id15，然后BW_VOTE_TBL id3。
共享队列、NC volatile32、Run137 AP00/数据NX与167数据/138指令ECATS门槛保持。

- PERF用Gen8可变表格式：version0/type1，GX/CX两个count/stride段，共17word，20word对齐。
- 仅开放一个正GX档222MHz/虚拟level0x34和现有GMU475MHz/level0x38，另有各自off档。
  222MHz/0x34在板级四份电源配置（三个显式speed-bin和一个fallback）中相同；
  不猜speed-bin，不使用受CPR rev0修正的更低corner，不建立完整DVFS。
- 物理电压索引及依赖来自只读实时command DB的gfx.lvl/cx.lvl/mx.lvl；
  gmxc.lvl存在时按厂商算法使用，缺失或dummy时回退mx。GX无CX依赖按厂商0xff编码。
- BW按原DT的12档DDR/2档CNOC及实时SH0/MC0/ACV/CN0地址、unit、width、VCD生成，
  保留160word固定布局、VCD commit/wait、14bit饱和及ACV bit2阈值。
  Gen8.2.1配置不含GMU_AB，故只构造peak，不伪造average支持。固定ACV不要求无用unit/width非零。
- 所有表先在CM3释放前构造；缺资源、重复、损坏或越界command DB返回86，不释放CM3。
- seq1/seq2请求都需要精确req_hdr和消息id匹配的ACK，data和现代status必须均为0。
  不支持、非零返回、坏包、错误关联及超时仍捕获后复位，保留backing/rails/clocks，不自动重试。

表下发是实际协议推进，但仍是被动配置。本轮不发CORE_FW_START/DCVS/default votes，
不启用GX/CP；RSC/PDC、固件内存服务及完整安全/调度生命周期未就绪前不冒进。
没有宣称HFI tables已经在手机上通过，更不宣称GPU加速。

## 镜像与观察

```text
artifacts/current/run138/UniXNU-fairlady-run138-hfi-tables-boot.img
90,513,408 bytes
SHA256 73100de18fe9f2e43d82adf2000b66e68f6bb745f251501b356224b8e7ea7884
```

只换boot，不重刷21H461根盘。成功：
```text
GPU A840 gmu-hfi-tables fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=60015350 v=10403
```

失败看末行：s1/86为表输入/command DB拒绝，s6为PERF阶段，s7为BW阶段。
保留ack/d/e及at/v；FW阶段仍保留b/fs/va/sy/ao。无需长等或视频，拍完整六行HUD即可。
Hello/触控/CPU绘制路径不改；正确Run36 shim/UEFI/DTB、4GiB/1GiB RAM Data、
cpus=1、208项var与物理盘写入OFF保持。无真实SEP/数据加密，运行资格仍false。

## 验证与来源

`hfi-tables-source.json`固定同版厂商revision及新增参考文件hash；
`hfi-profile.py`逐一核对四份板级电源配置、DT总线表和Gen8.2.1能力。
`hfi-tables-test.cpp`覆盖资源解析、gmxc回退、依赖、VCD、饱和、坏DB；
`hfi-boot-test.cpp`覆盖两条真实格式命令、环绕/填充/空间、负ACK与reset隔离。
本轮将实际coldboot正负例显式加入test.py常规入口，并运行旧Run137完整模型及照片NO_ENTRY复现。
ASan/UBSan通过不等于实机或固件模型验证。

```sh
python3 patches/run138/build.py
TMPDIR="$PWD/out" python3 patches/run138/test.py
TMPDIR="$PWD/out" python3 patches/run138/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run138/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run138/build/fairlady/kernel/kernel.macho --report out/current/run138/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run138/prelink/kernel.prelinked.macho --report out/current/run138/analysis/early-prelink-alignment.json
python3 patches/run138/verify.py
python3 patches/run138/snapshot.py
```

完整源码relink/prelink，无二进制指令patch；保留触控/UFS/panic/PLL/NC汇编及旧发布哈希回归。
日志与构建在项目out/，不使用大/tmp；未发布首构建（ACV固定资源验证收紧修正前）归档
`out/build-attempts/run138-first/`，不是待测产物。旧镜像/发布快照不覆盖，未操作手机。
当前候选实机待测。完整历史：`docs/history/run138-hfi-tables.md`。
