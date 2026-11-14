# Run110：真实触摸后停止，修复损坏包停轮询策略

更新：2026-10-31。源内核、宿主模型、原生ABI/对齐与容器验收通过，实机待测；未操作手机。

## Run109新证据

用户确认“可以单点”，后续失效，继续触摸n/f/e也不再增长。两张照片：

| 照片 | copy/retire | TOUCH共同字段 | UI退出记录 |
| --- | --- | --- | --- |
| 18:34:58-069 | 533/532 | T1/05 corrupt r=ffffffb6 v=fe n=2736 f=2736 b=1f e=41 | SB X1/E1，CM0 |
| 18:39:30-452 | 828/828 | 完全相同 | SB X1/E1，CM X1/E1 |

结构化证据和原照片摘要在`patches/run109/hardware-20261031-touch-feedback.json`。
前图可见部分“滑动来关机”，后图可见日期/状态文字；copy/retire继续增长，但sample仍B:0/n34。
不能因该采样为B:0否定照片中的文字，也不能由copy增加就宣称每帧渲染稳定。

这次有用户确认的真实单点交互，不再只是错误释放n=1。
但持续触控未通过；SpringBoard和containermanager的异常退出原因也未取得。
没有这次panic正文，不能把UI退出或触控FE解释为旧panic的确定原因。

## 已定位的生命周期问题

Run109为限制错误，加入连续三次0xfe后清ready、返回-74并令timer永久停止的策略。
当前corrupt/-74、n/f/e固定且显示继续活动与此路径一致；仅重建UI不能恢复已停的内核触控timer。
不能把e=41误当“连续41次”：e是累计值，之前可能有正常帧重置连续计数。

vendor `syna_tcm_v1_read_message()`在读/分派错误后返回调用者，不能据此推出应永久撤销后续输入事件。
本轮保留错误的真实语义，修正本项目过强的停止策略；不宣称已查明最初损坏包为何出现。

## 修改

1. 仅运行态v1的0xfe保留ready并返回-74，累计/连续计数分别在UINT32_MAX/UINT8_MAX饱和。
2. timer释放确实持有的触点后继续排队，错误连续时延迟为8/16/32/64/128/250ms；每次只处理一个包，不忙等。
3. 有效contact frame清连续计数并回到正常8ms；不把损坏包、释放或恢复尝试计为有效帧。
4. 其他致命header/长度/坐标/transport错误仍停止，初始化错误不转为成功，v2原CRC/重试不放宽。
5. 保持四行HUD和panic优先。UI异常行压缩BB/SB/CM计数并加入首个SB退出st/ns/c；只是原始状态/namespace/code，不自动判为jetsam、缺服务或触控导致。

不设置终身错误总数上限，而是限制每次工作量和持续错误时的频率；若一直失败，保持recover/-74并继续记录e，
不假造输入成功。控制器若确实需要复位或GPI等额外适配，该策略未必恢复触摸，需要实机验收。
不发送额外配置命令、不刷控制器固件、不复位共享硬件、不改GPU或显示后端。

## 验收

- ASan/UBSan直接提取实际timer与release函数，连续500个损坏包仍排队，延迟上限250ms；已有触点只释放一次，没有假contact frame。
- 随后的有效触点使实际timer恢复8ms，f/n继续增加；坏header仍停止并释放持有触点。
- 四种v1协商尾部、计数饱和、旧Run108固定读长错误重现、原v2/GENI PIO/SE DMA与真实SMMU前置拒绝通过。
- 四行实际framebuffer、首个SB退出st/ns/c、fault/panic优先、formatter前原始原因通过。
- 原生207槽HID ABI、源码/预链接MMU-off对齐、四份源码差异正反向检查、正确Run36固件及Android/FAT封装回读通过。

首跑HUD fixture仍断言旧`UI BB X=1 E=1`，失败日志保存为`host-tests-first-layout-failure.log`；
按新格式更新断言并增加真实SB退出原因检查后通过，没有重编或放宽生产实现。
旧通用SMMU fixture冲突仍保留，不改记为通过。
GPU四组A8xx组件测试和15T板级事实证据沿用Run109，不当作本轮GPU硬件验收。

正确Run36 Shim/UEFI/DTB、原29个可执行组件和codeless驱动、按键/显示/keystore归档、
ADT/trust/seed/启动参数均与Run109相同。五项预链接资格仍false，`hardware_tested=false`。
Run106/107/108/109原快照不覆盖；本轮另存源码/配方/证据快照，不是独立从零构建包。

## 镜像与测试

```text
artifacts/current/run110/UniXNU-fairlady-run110-touch-start-boot.img
90,329,088 bytes
SHA256 4eeb97860c6a5688afa5fc6de83d743cc7cf9335dab8c1b524b2fa95a4476e76
```

源码内核SHA256 `b8642cc478c72ea719f9a35319623d4f9e648ee5640750424d571eeb3351de8b`；
预链接SHA256 `8cceaf7dd4d54dda7be567cdac4733044d7363242f6b80a38b0c7e44318e1881`。
沿用Run92的21H461根盘，SHA256 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run110/UniXNU-fairlady-run110-touch-start-boot.img
```

确认RUN110/init208；若UI退出行替换了版本行，按镜像路径/摘要核对，不以HUD缺少RUN字样误判。
轻点/滑动一阵，重点看recover/e增长后f/n能否继续增加、实际界面能否恢复响应。
若持续无反应，拍完整四行及SB st/ns/c即可，无需长时间盲等、密集录像或强制复现panic。
电源页只取消，不滑动关机；必要时可换回Run107撤销触控启用，根盘不变。
仍4 GiB真实RAM、1 GiB RAM Data、init208、无SEP/密码/数据加密保护，RAM Data重启丢失，物理写入关闭。

## GPU与组件整理保持独立

用户提供的NativeAdreno-myron **a8xx**分支已确认有真实A840公共层，而不是只有A740。
四组模型和实际15T GMU/专用GPU SMMU事实已核对，组件已整理为兄弟目录，未初始化Git或推送。
详细来源、许可证问题与尚未完成的板级/用户态依赖见[组件记录](../component-repositories.md)。
本轮不为GPU改变已能触摸的显示/输入基础，先验证触控恢复，再分阶段推进Gen8.2.1适配。
