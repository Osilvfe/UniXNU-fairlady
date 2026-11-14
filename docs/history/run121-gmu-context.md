# Run121：按 SCTLR.M 选择停用的 context bank

更新：2026-11-02。

## 实机停点与代码缺陷

Run120 证据：`patches/run120/hardware-20261102-2310.json`。

```text
GMUM FAIL s=4/3 r=e00002bc sc=240406 cb=ffffffff e=0 st=0 p=0 off=0
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
```

失败发生在选择 bank 前；SCR0.CLIENTPD=0，未编程 context、未改 SID5 路由、未进入 ECATS。
`off=0` 是提前返回时的初始值。TCM 写入和版本回读仍通过。

旧代码要求整份 SCTLR 为零。禁用的 context 可以保留非零配置位，是否启用由 SCTLR.M（bit0）决定。
上游 `ArmSmmu4KProgramDisabledContext()` 只拒绝 M=1 的 bank，随后先写 SCTLR=0，再配置寄存器。
本轮联网核对固定提交 `UniXNU/ArmSmmu4K@8bb168ad058c28d5c04f179ba407875eacba7ef3`；
下载原文与本地上游 checkout 逐字节相同，来源见 `patches/run121/context-bank-source.json`。
参考原文不编译进内核，既有 ArmSmmu4K 页表/编码源码保持不变。
这是可复现的筛选缺陷，但照片未包含各 bank SCTLR，不能定为实机失败的唯一原因。

## 修正与保护范围

- 继续排除任何有效翻译 stream 指向的 bank，只允许 GPU 专用 SMMU 内 M=0 的 bank。
- 显式写 SCTLR=0、确认全零回读后才写 CBA2R/CBAR、ACTLR、TCR/TTBR 和 MAIR。
  清零回读失败返回细节 17，不继续编程、安装 SID5 路由或触发 ECATS，内存仍保留。
- 不放宽结束时 SCTLR=0、TLB 同步和 SMR/S2CR/TBU 恢复检查。
- 保留临时精确 SID5 路由及 142 页 ECATS，不修改 SCR0、其他 bank、apps SMMU 或 UFS。
- CM3 保持复位；没有启动 GMU、建立 HFI 或启用 GPU 加速。

## HUD 与测试要求

仍为六行。成功应同时看到：

```text
GPU A840 gmu-ecats fw=4/4
GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

若仍没有合格 bank：

```text
GMUM CB s=4/3 sc=<SCR0> scan=<检查数>/<已路由数>/<已启用数> ctl=<最后读取的SCTLR>
```

计数是互斥筛选结果：已路由 bank 不再读取/统计启用位；ctl 是最后一个未被路由排除的 bank 的 SCTLR。
若所有 bank 都已有路由，则 ctl=0 是初始值。此路径不写任何 context、路由或 TBU。
其余错误仍显示完整 GMUM FAIL，1..16 含义沿用 [Run120](run120-gmu-ecats.md)，17=编程前清零回读失败。
请拍完整 GMUM 行；无需密集录像或重新刷根盘。

## 离线验收

执行本轮 build/test/hardware-audit/gpu-reference、源码/预链接两次 early-alignment、verify 和 snapshot。
新增 ASan/UBSan 回归：

- 用 Run120 原头文件重现所有 SCTLR=0x1066 的停用 bank 被拒绝，且未发生写操作。
- 修正版接受该场景，首次 MMIO 写入是选定 bank 的 SCTLR=0。
- 已有路由及 M=1 的 bank 不受影响；无合格 bank 时计数正确且零写入。
- 不能清零时只发生一次清零尝试，不触及 TBU/其他配置寄存器。
- 使用实机 ID0/1/2、非零停用 SCTLR，完整核对 142 页 ECATS 并恢复原路由/TBU。
- 继续覆盖超时、PAR fault、恢复失败、触控恢复、UFS 首错、六行 HUD 与完整 panic 重绘。

容器校验确认原 Run36 shim/UEFI/DTB、同版 ADT/trust/208 项 initial-var、显示/按键/密钥库 archive 未改。
离线通过、实机待测；五项运行资格保持 false，未操作手机，旧发布物与快照不变。

## 产物

```text
artifacts/current/run121/UniXNU-fairlady-run121-gmu-context-boot.img
90,497,024 bytes
SHA256 94b88b6b002056d45047aaffecbc0e18bf2f0dae599ecf99c4f5c214ac9de792
```

根盘仍为 `artifacts/current/run92/unixnu-root-21H461.img`。4 GiB RAM、1 GiB RAM Data、cpus=1、
物理存储写入关闭；RAM Data 重启丢失，不提供真实 SEP 或密码/数据加密保护。

## 后续实机结果

`patches/run121/hardware-20261102-2328.json`：`s=4/14 cb=14 e=1 st=0 p=0 off=1`。
cb 用十六进制打印，14 即 bank20；已越过筛选、清零、配置回读、使能，结束时关闭 context 并完成 TLB 同步。
旧 ARM TBU 预检返回14，未写 TBU 或改 SID5 路由，尚无硬件转换结果。
本板 DTB 的 `qcom,qtb500` 在匹配 SM8850 厂商源码中选择另一组寄存器（0x410..0x458），
不能用此前 ARM TBU 的 0x0..0x30 推断 QTB 忙闲。
后继 [Run122](run122-gmu-qtb500.md) 更换接口，不通过放宽旧忙闲判断来绕过错误。
