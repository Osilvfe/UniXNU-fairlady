# Run109：TouchComm v1协商尾部修复与panic原因优先出屏

Run108照片显示`reply r=fffffffb v=fe n=1 b=1f`；`0xfe`是PACKET_CORRUPTED，不是idle。
旧错误路径会提交空释放，所以n=1不能证明收到手指。用户另反馈底部出现`panic **`后冻屏，未取得panic正文。
本轮修复已重现的协议读长缺陷并改善panic显示；**尚不能断言读长就是实机FE或panic的唯一根因**。

## 源码改动

- `protocol.patch`、`protocol-header.patch`：首个v1 identify继续探测CRC/extra RC；后续按协商读取payload+3/+5/+6/+7，不再全部+7。HBP尾段同样调整；有附加尾部时检查最终EOM，保留v2 CRC/重试。没有新增v1 payload CRC校验。
- 仅运行态v1轮询允许单独0xfe后继续，不产生触点；累计e增加，连续三次损坏停止设备并报-74。只有有效解码触点帧重置连续计数；其他致命协议错误仍失败。
- `touch.patch`：仅持有触点时发释放，移除错误/stop路径的无意义空报告；f记录解码帧，n记录成功提交HID报告，两者均不能代替UI响应验收。
- `console.patch`：panic不先清整个屏幕，row4直接显示标题、caller及原始FORMAT，再调用vsnprintf输出MESSAGE和原完整诊断。不是panic根因修复，也不能保证硬件死锁时一定有输出。
- 原按键/显示/keystore归档、启动参数、init208、4 GiB真实RAM/1 GiB RAM Data、同版根盘及正确Run36固件不变；GPU仍未启用，GPI仍未实现。

依据固定OnePlus vendor `5ab2a689ff87d7d28c511f1762cf41c1b90d965a`的S3910 TouchComm v1实现。
本次取得的Pagani当前S3910与Run108固定输入相同，没有可直接替换的新上游修复。
完整源码、相对Run108差异、严格读长模型和panic framebuffer测试均保留；[详细记录](../../docs/history/run109-touch-protocol-panic.md)。

## 构建与验收

```sh
python patches/run109/build.py
python patches/run109/test.py
python patches/run109/hardware-audit.py
python patches/run109/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run109/build/fairlady/kernel/kernel.macho --report out/current/run109/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run109/prelink/kernel.prelinked.macho --report out/current/run109/analysis/early-prelink-alignment.json
python patches/run109/verify.py
python patches/run109/snapshot.py
```

构建和快照均拒绝覆盖发布物。ASan/UBSan、四种v1尾部组合、旧+7读长错误重现、三次损坏限流、
空报告抑制、实际formatter前framebuffer、四行HUD、最终207槽HID ABI、早期对齐及封装回读通过。
沿用Run108直接测试真实触控SMMU前置拒绝的方式，不把旧通用SMMU fixture失败改记为通过。
五项预链接运行资格仍false，实机待测；没有操作手机。

## 测试镜像与观察

```sh
fastboot boot artifacts/current/run109/UniXNU-fairlady-run109-touch-start-boot.img
```

镜像90,329,088 bytes，SHA256 `5a5886575a2a3aa606391c49b19365f431ca8be63f860e89490e2f9491317932`。
**无需重刷unixnu根盘**，沿用Run92的21H461。正常时仍四行HUD；第二行示例格式：

```text
TOUCH T1/05 corrupt r=ffffffb6 v=fe n=0 f=0 b=1f e=1
```

示例不是实机结果。T为协议版本，/05是最后一次wire command，不表示当前正在执行command5。
f为成功解码帧数，可包含零触点帧；n为成功提交HID数；e为累计损坏包，b=1f只是绑定属性齐全。
轻点/上滑时拍完整四行并观察f/n/v及实际界面响应，不只看n。
若再次自然出现panic，优先拍caller、FORMAT和MESSAGE，无需为了补信息强制复现。
可换回Run107撤销触控启用；RAM Data重启丢失，无SEP、密码或数据加密保护，物理写入关闭。
GPU固件采集仍用Run108只读脚本，待自然回到Android再做，不必打断本轮测试。

## 用户补充GPU参考与组件整理

已核对`zg7681/NativeAdreno-myron`，不能只看默认main的A740介绍：**a8xx**分支
`5bbeb3b8d049a637a595090319835a49e58a8b56`真实包含A840 ring/CP/IRQ/CP-timer及Turnip continuation策略。
四组软件寄存器模型ASan/UBSan通过，代码未链接进Run109。
实际DTB进一步确认GMU0x03d37000、GPU SMMU0x03da0000，stream0/1/2/5属于GPU专用SMMU，不是apps SMMU。
选择性板级事实已单独校验；仍需Gen8.2.1供电、固件、GMU/AQE及用户态/呈现适配，不能直接启用默认A740服务。
已整理兄弟目录`NativeUfs-fairlady/`、`NativeAdreno-fairlady/`，不移动现有输入、不初始化Git/推送、不修改镜像；
见[组件目录和发布边界](../../docs/component-repositories.md)。

## 发布后实机补记

用户确认可以单点，随后失效；两图的f/n=2736、e=41和corrupt/-74固定，但copy/retire继续增长。
用户确认继续触摸也不再增长，符合本轮连续三次损坏后永久停timer的路径，不是整机冻结。
另有SB/CM异常退出，原因尚未知。证据在`hardware-20261031-touch-feedback.json`。
后继[Run110](../run110/README.md)改为限速恢复并保留真实错误；原镜像、离线报告及发布快照不覆盖。
