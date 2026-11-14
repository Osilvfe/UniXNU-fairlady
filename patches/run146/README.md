# Run146：CP SMMU安全窗口与RAW发布闭环

2026-11-04 21:15实测更新：s26/W=3d7e650/v1之后报告崩溃；W为写前记录，不能等同故障PC。
无ACK或CP完成证明，不再作为当前待测入口；改测Run147。原镜像及源码快照不变，以下保留发布时说明。

Run145已报告再次进入900e，最后为 `GPUX live s=26 TX=83 v=d00b83`。
这是RAW传输前标记，未取得ACK，也不能从照片确定崩溃指令。按用户要求不再采集900e。

本轮重新fetch myron/a8xx仍为5bbeb3b；CP包一致，不盲目改为A740 ring。
匹配厂商KGSL路径在GPU启动前要求配置CP SMMU aperture，本地遗漏该步骤：
- 对实际自有GPU context bank调用安全函数0x42000c1b、四个VAL参数；
  不硬编码bank0，不修改GMU SID5，不混同HOST pipe aperture。
- 先查询可用性；保留x6中断恢复，有界处理一次BUSY；
  不可用或失败停s21/102，不进入vote/OOB/RAW，无绕过路径。
- PUBLISH、实际doorbell写前W、写后NOTIFY补齐发布闭环，仍只更新现有末行。
  PUBLISH地址是GMU HFI IOVA，W/NOTIFY地址是doorbell PA，均不是ACK。

镜像：`artifacts/current/run146/UniXNU-fairlady-run146-cp-aperture-boot.img`
90,525,696字节；SHA256：
`9b9f07c1f29c06ab45fb363c3286fa7fffb7ac2eb798f1e9d532b6546aad20a0`。

只换boot；21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、原CPU显示/触控/panic不变。
保留Run145的GPU微码RO/EXEC、非特权ECATS、RAW忙时隔离及ZAP验证。
修复的是确认的源码遗漏，未由崩溃PC证实因果，实机待测，尚非GPU系统渲染。

```sh
TMPDIR="$PWD/out" python3 patches/run146/build.py
TMPDIR="$PWD/out" python3 patches/run146/test.py
TMPDIR="$PWD/out" python3 patches/run146/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run146/gpu-reference.py
TMPDIR="$PWD/out" python3 patches/run146/verify.py
python3 patches/run146/snapshot.py
```

成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`。
失败请拍完整六行，尤其s21/102的ap/cb/smc字段，或最后PUBLISH/W/NOTIFY/ACK/BUSY/IDLE。
来源：`aperture-source.json`、`docs/history/run146-cp-aperture.md`。旧镜像/快照不覆盖。
