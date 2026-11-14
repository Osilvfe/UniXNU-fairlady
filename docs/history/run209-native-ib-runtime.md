# Run209：原生 IB 层级与运行期提交闭环

## Run208 实测

照片 `out/current/run209/analysis/run208-20261109-114837.jpg`，原始路径与哈希见 `patches/run209/hardware-run208-20261109-1148.json`：

```
GPU A840 gpu-runtime-fail fw=4/4
GMUM E=3 n=19 pg=4263 cb=20 hw=4263/4263 sid=5 on=1
GPUR M=36 E=0 b=0 op=5/e00002ca q=0/0 r=0 cm=5/5/0 kg=3
```

没有显示CHK拒绝。标准BO映射仍为五次成功；0xe00002ca是XNU的kIOReturnIOError，不是前轮Unsupported。q只在完整提交、设备fence和后置cache检查都成功后增加，因此q0/0既不能说明已经执行shader，也不能证明没有发送GPU工作。原代码把cache、RAW传输和idle归为同一个错误，本照片不能区分这些边界。M36是十六进制阶段，不是完整Metal通过标记。

## 结构修复

固定源码 `out/build-support/run199/mesa/src/freedreno/vulkan/tu_cmd_buffer.cc` 的concurrent-binning路径明确要求在IB1运行，并记录IB2会挂起。上游NativeAdrenoSubmit/Ring将用户顶层IB直接放在ring下，入口先做CACHE_FLUSH7/CACHE_INVALIDATE7/WFI再启用BOTH；源码及PM4 XML哈希固定于 `patches/run209/reference/framing-inputs.json`。

原本封装是：

```
RAW/ring → 私有IB列表（IB1） → Turnip顶层（IB2） → Turnip子IB（IB3）
```

本轮改为：

```
RAW/ring → 私有拼合的Turnip顶层（IB1） → 重定位子IB（IB2）
```

整批顶层原快照保留，按提交顺序复制到一个连续私有根流；根流不再用IB包调用每个顶层。子IB、DrawState和BR/BV amble仍递归快照并重定位，不展开子调用、不删除或改写用户控制包来绕过验证。普通IB层级上限为2，其他图遍历仍受八层递归/周期/预算限制。

seal逐词比对拼合内容与私有原快照，检查每项地址/长度、精确缓存入口和双线程清理尾；再由原19词RAW封套进入根流。额外根拷贝计入原1MiB arena命令预算，不够则发送前拒绝，不扩GPU VA或任意映射权限。128个buffer的ABI上限保持。每次submit重置root/entries，连续两次提交有生产路径回归。

入口按固定上游参考补CACHE_FLUSH7（0x32）、CACHE_INVALIDATE7（0x33）、WFI及BOTH线程选择，避免仅做CPU cache处理却遗漏GPU UCHE入口维护。末尾原双线程DrawState/amble清理、私有CACHE_CLEAN fence及实际健康检查保留。

额外IB层是已确认的布局缺陷，但它是否正是Run208本次IOError的触发原因，仍需实机验证，不能把主机模型当成芯片复现。

## 有界失败信息

沿用原第五行，CHK优先；无CHK而出现运行期失败时显示：

```
GPUE RUN s=3 tx=54 ack=... idle=0 f=0/1 x=...
```

- s1：入口健康/计时频率或HFI串行就绪；s2：封套；s3：RAW传输；s4：idle；s5：私有fence。
- s7/s8：BO前置/后置cache检查失败，另显示bo句柄。
- tx是十六进制RAW返回值；100..104分别是host/scanout、长度/boot、所有权、就绪、序列等发送前门控，0表示RAW传输成功。54是原协议返回码84，不能当成errno。
- ack是当前HFI replyStatus，须结合s/tx解释，发送前失败时可能仍是上次回复。idle沿用原1..6原因，0表示尚未进入本次idle；f为实读/预期fence，x为SMMU kind与异步kind打包值。

保留首次运行期失败，原第六行GPUR继续输出M/E/b/op/q/cm/kg。不增加HUD行或刷屏，不改panic绘制。提交可能已进入DMA而完成未知时继续poison并保留arena/BO/引用，不重试、不强行回收；封套尚未发送失败则保持safe。

## 本地验证

13个ARM64对象源码编译并完整重链；原Surface/VM/显示/触控/原panic/签名与根盘回归、83组正常包及128种opcode短形状ASan/UBSan、封装/指令/只读压缩策略审计通过。

生产submit和execute在主机受限模型中执行，覆盖：
- 旧IB列表封装触发第三层拒绝，新布局保持顶层IB1和嵌套IB2。
- 同批顺序、128buffer、源覆写后私有快照不变、根首尾/元数据篡改和空间不足拒绝。
- 真实RAW命令图的私有fence包解码后才写模型完成值，不再在mock transport中直接写成功stamp。
- 前/后cache失败、等待fence拒绝、arena失败、RAW失败、idle失败、无设备fence、健康失败、频率边界、poison及未完成DMA引用保留。
- 失败信息原屏幕行内显示、最坏有效字段长度及每种容量的终止符/guard。

模型只解码这些控制、层级和私有fence，不执行shader、完整PM4或GMU固件；不能由此宣称GPU/Metal/IOSurface真实渲染通过。上游源码来自已有固定参考，不是声称本轮远端最新版已在本机运行。

## 产物与观察

只换boot，继续21H461根盘：

`artifacts/current/run209/UniXNU-fairlady-run209-turnip-metal-boot.img`

100,237,312字节，SHA256 `71a4fc4fcaab01b449193299b412038423afd3a3b3f5efdf99dd834ba86e6030`。预链接内核128,110,592字节，原128MiB UEFI读取上限余量6,107,136字节。源码归档 `out/current/run209/analysis/source-snapshot.tar.gz`。

失败拍完整GPUE与GPUR两行；不必等待Hello或密集拍照。完整离屏通过仍要求M650f/E0/b0/q=N/N、N>0及实际像素检查；这不是系统Metal合成或60fps验收。

真实Turnip/probe/签名/trust/addon与Run208逐字相同。Run36 UEFI/shim/DTB/签名/FAT封装、4GiB/1GiB RAM Data/init208、WC共享映射、定向签名授权、UFS 30秒/无重试、触控/原panic/六行HUD、物理写入OFF保持；原发布物与源码归档不改。硬件待测。
