# Run165失败后：首取指与固件RAW路径复查

## 结论先行

用户已明确确认Run165进入900e，不再追问或要求重复测试。
照片`2026-11-06-10-54-31-998.jpg`的SHA256已重开核验，实测记录在
`patches/run165/hardware-20261106-1054.json`。
CSW窗口修正是确定的合同修正，但没有消除故障，不能再把它列为待验证的唯一根因。

本轮没有找到可证明解决900e的新生产修复，**没有构建Run166**。
不发只换常数/HUD的新boot，不扩大TSB、不绕签名、不把普通RAM交给secure句柄。
Run165的boot、源码、测试及1184文件发布快照保持不变；新证据和审查报告另存。

## 新取得的固件原字节证据

对实际嵌入的未改动`gen80200_gmu.bin`做Thumb反汇编，SHA256仍为
`259c6a9f3b59333da4d99a966dc313853b571989b35022464ceb38e9aaef4e8c`。
下面是固件地址，不是CPU崩溃PC，也不是Run165的动态追踪：

| 固件入口 | 静态行为 |
| --- | --- |
| `0x10a74` | RAW131交给`0x8de4`，有界复制请求，调度事件`0x31` |
| `0x7930` | 该事件调用`0x7b7c` |
| `0x7b9a` | 检查首次启动状态；尚未启动时先调用`0x8ce8` |
| `0x8d80`–`0x8d90` | 从固件维护的描述符加载真实ring GPU地址，编程CP_RB_BASE |
| `0x8d94`/`0x8d96` | 设置值1，写GMU视角`0x44002054`，对应CP_SQE_CNTL |
| `0x7bb0` | **随后**调用`0x16b04`，才将RAW里的PM4复制进ring |
| `0x7bb6`/`0x7bca` | 继续ring提交与回复路径 |

因此，HWSCHED RAW的首次SQE启动本来就先于首条PM4入环。
“最后是CP_INIT的doorbell”不意味着硬件已经解析到CP_ME_INIT；应核对取指、ring DMA及安全归属，而非只改PM4。
它也不证明Run165已执行到SQE，更不能仅凭静态顺序宣称找到了故障指令。
先前Run156空ring、无CP_INIT仍900e的实测仍有价值；它排除了“该PM4是必需触发条件”，不单独证明取指根因。

另有两项防止误修的复核：

- `0x944e`–`0x9456`由固件自己在CSW SMMU记录中写magic与ASID哨兵。
  原厂分配回调也是分配/映射，不应凭空在AP侧再初始化该GMU所有的数据。
- `0x8d48`写的是GMU视角偏移`0x194`；主机INT_0_MASK是`0x188`。
  不能把两者混为一谈，不能由这段反汇编就认定主机IRQ屏蔽已被覆盖或应全部放开。

可重复的只读审计与负例：

```bash
TMPDIR="$PWD/out" python3 scripts/test-fairlady-cp-first-fetch.py
python3 scripts/audit-fairlady-cp-first-fetch.py
```

三组测试覆盖固定固件、六个指令窗口及三个literal的逐项突变、错误哈希、截断/重复/缺失代码记录。
这些是离线原字节/边界回归，**不是固件仿真、DMA成功或实机根因测试**。
报告另存`out/current/run165/analysis/cp-first-fetch-review-20261106.json`；`--output`拒绝覆盖既有报告。

## 本轮再次核对的合同

- 首条RAW的11字HFI/PM4、parity、四字对齐及doorbell，与固定SM8850厂商源码一致。
- 真实SQE/AQE仍去掉首4字节，并映射RO/EXEC；APRIV及206项寄存器不是缺失项。
- GPU/GMU的实际SID0/SID5及secure SID2分开；ECATS不等于CP的真实DMA/XPU许可。
- 本板DT是V500；非V500的HUM/DORA补写不适用，不盲搬。
- Gen8.2的HWCG开启在CP boot之后；不能把整个后置函数提前当作已确认的缺步骤。
- PAS尚无执行证据；原厂禁止主动给PAS元数据注册SHM bridge的规则保持。
- 222MHz仍是原厂合法档位，不以原厂当前191MHz为由改频。

## 上游复核

通过当前7890代理重新核对并fetch13T参考的远端引用，没有checkout/reset它的工作树。
myron/a8xx仍为`5bbeb3b8d049a637a595090319835a49e58a8b56`。
13T设备仓库最新为`09dccc8a3b120516e0f5e9a374b9e1c85931b459`，本次新增的是上游适配计划；
未取得可直接替代本机Gen8.2.1首CP启动的已验证修复。其A830实机加速基线的参考价值不变。

## 下一轮门槛

仍缺少真实CP取指/DMA的stream/VMID/XPU合同和动态错误位置；不能把最后一屏补成故障PC。
先获得具体的源码/硬件合同反例或可验证的诊断方案，再构建候选。
仅靠已有本地模型无法排除所有后续硬件问题，不宣称“一次性修完”。
本轮未操作ADB、刷写、重启或采集900e密文dump；根盘、UEFI、CPU显示/触控/panic与六行HUD均未改。
