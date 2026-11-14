# Run145：CP启动微码权限与AO-only忙等待

发布后：用户报告再次进入900e，最后TX=83/v=d00b83、无ACK。
旧镜像/快照不改，新候选为Run146；见 `docs/history/run146-cp-aperture.md`。

Run144照片最后为 `GPUX live s=26 step=0 v=0`；这说明已进入CP初始化，
不是CP初始化完成。用户报告随后崩溃，尚无明文PC证明具体故障指令。

对照NativeAdreno-myron/a8xx和匹配OnePlus Gen8.2.1源码：
- CP_INIT包与myron/厂商一致，不盲目替换为A740 ring或手工SQE启动路径。
- GPU SQE/AQE微码应为RO+可执行、非privileged-only；修正旧0x303为0x301。
  GMU微码仍保持原privileged权限，pwrup/fence仍privileged RW/NX；不改SID5。
- SID0 ECATS现在按实际GPU范围权限测试unprivileged data/instruction，不能只测privileged成功。
- HFI RAW发布前标记in-flight，直到AO BUSY清零才允许读GX；
  忙等待只读AO/GMU/SMMU健康，RAW失败采集也不碰GX，保留资源不重试。
- 仍六行HUD；末行TX/ACK/BUSY/IDLE区分阶段，正常早退恢复错误；
  不新增滚屏，原panic/scanout保护保留。

镜像：`artifacts/current/run145/UniXNU-fairlady-run145-cp-start-boot.img`
90,521,600字节；SHA256：
`6e4b679a27fb16cf4d384ce7390002bb19ddeb973dd86a0674a1e74982aeedfa`。

只换boot，21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项initial-var、物理盘写入OFF不变。不操作手机，实机待测。
这不是已经确认修好崩溃或实现GPU渲染。

```sh
TMPDIR="$PWD/out" python3 patches/run145/build.py
TMPDIR="$PWD/out" python3 patches/run145/test.py
TMPDIR="$PWD/out" python3 patches/run145/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run145/gpu-reference.py
TMPDIR="$PWD/out" python3 patches/run145/verify.py
python3 patches/run145/snapshot.py
```

成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，不是单看ACK或phase。
失败请保留最后完整六行，尤其GPUX的TX/ACK/BUSY/IDLE或具体错误；不用长等。
来源与限制：`cp-start-source.json`、`gpu-ucode-test.py`、
`docs/history/run145-cp-start.md`。原始Run143 dump仅保留本地，不纳入快照。
