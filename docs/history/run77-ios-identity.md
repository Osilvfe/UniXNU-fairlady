# Run 77：纠正 iOS 软件身份与前置条件审计

## 确认的遗漏

接受用户提出的前置步骤核查。实际 Run 76 ADT 与 Run 75 一样，根 `model` 仍为
`OnePlus 15T`，缺少 `target-type`；此前 `iphone_identity=True` 仅写四项安全状态。
这不等于完成 Apple 用户态身份。上游 `docs/zh/guide/mobilegestalt.md` 明确要求
iOS 的 root model/target 与 phone 产品身份配套，硬件 compatible 则保留本机值。
本地官方 Manifest 核验记录也确认原系统为 iPhone X / 20H392 / d22ap。
**身份遗漏已确认，但没有证明它就是容器错误 51 的根因。**

## 本轮修正

源码修正 `scripts/make-fairlady-adt.py`，不改签名内核或用户态程序的身份判断：

- 根 model=`iPhone10,3`，target-type=`D22`。
- `/product` 的 product-name/product-description=`iPhone X`、phone idiom、
  artwork subtype=2436、scale=3、thin-bezel=1；chosen display-scale=3。
- `/buttons` 仅 hold/voldown/volup，home-button-type=2，不宣称已有实际按键驱动。
- 本机 compatible=`oneplus,fairlady\0qcom,sm8850\0`、product/model=`PLZ110`、
  board-id、CPU/GIC/timer、真实 512 MiB 内存请求和四项既有安全状态均不改。

原来按完整源生成树逐字节验证的 owned-memory 更新器仍保留严格门禁。
只新增对准确历史不完整身份模板的识别，再用当前源生成完整身份；
未知 model、硬件 compatible、UUID、截断树仍拒绝，不做任意二进制属性替换。
`legacy_iphone_identity` 仅用于识别/测试准确旧输入，不是 CLI 发布选项。

为得到可归因的对照结果，本轮只修身份，不同时改变 Data 内容、权限或服务策略。
内核源码重链接只更新 RUN77 标记，服务探针源码不变，不新增探针。
仍使用同一个初始为空的 RAM 种子，重启恢复，因此不会沿用上次运行生成的 MobileGestalt 缓存。
不启用 Skip Setup，不禁用 watchdogd/launchd，不修改根验证、签名或 SEP 能力。
软件身份名称不是 Apple 硬件认证、密钥或真实 iPhone 硬件的声明。

## Data 审计：不能把骨架称为等价初始化

新增可重复的 `scripts/audit-fairlady-initial-var.py`，对比固定原盘的 7z 元数据清单
与实际链接的 Run 73 `kern_exec.c` 目录初始化。清单 SHA256 为
`380ab96754a49e8e94385f0293c0136b9e0e623c6cdea22ac36f6af4fb4b3d61`。
排除项只限 `/private/var/staged_system_apps`，没有丢掉 MobileAsset 初始资源：

| 项目 | 原盘初始 var（排除预置应用） |
| --- | --- |
| 目录 | 160 |
| 普通文件 | 36，共 589,907 字节，约 576 KiB |
| 符号链接 | 1，timezone/localtime |

这纠正了“var 大约 500 MB，因此不便完整核对”的先前判断：大部分是预置应用；
其余初始内容很小。36 个文件已从原盘独立读回，尺寸逐项匹配并记录 SHA256。
非 MobileAsset 的六个文件仅 103 字节，包括原始 `.GlobalPreferences.plist`
（`AppleLocale=en_US`、`AppleLanguages=[en]`）、`.forward`、`.localized` 和几个标记文件。
原盘没有可直接复制的已就绪容器数据库，不能编造用户/密钥记录替代初始化。

当前源码骨架只有 34 目录：与原盘共有 14 个，另加 20 个运行目录；
有 146 个原始目录未由骨架初始化，且七个共有目录的 mode/gid 不一致：

| 路径（省略 /private/var） | 原盘 mode/uid:gid | 当前骨架 |
| --- | --- | --- |
| mobile | 0711 / 501:501 | 0755 / 501:501 |
| mobile/Library | 0711 / 501:501 | 0755 / 501:501 |
| mobile/Library/Caches | 0700 / 501:501 | 0755 / 501:501 |
| mobile/Library/Logs | 0775 / 501:501 | 0755 / 501:501 |
| mobile/Media | 0750 / 501:501 | 0755 / 501:501 |
| root | 0750 / 0:0 | 0700 / 0:0 |
| run | 0775 / 0:1 | 0755 / 0:0 |

这些是 **boot initializer 的确定差异**，不是本图服务失败的因果证明；
服务运行时可能自行建目录，尚未测量其完整结果。
挂载和写入成功不证明 Data 等价。审计保存原始 UID/GID/mode、链接目标及 BSD flags；
本机解压文件的 host UID 不代表 APFS 内所有权。
报告及原文件在 `out/run77-analysis/initial-var-audit.json` 和 `initial-var-originals/`。
本轮未将这些文件写入 RAM 种子，亦未偷偷放宽权限或写手机分区。

## 构建、检查与产物

```sh
python out/run77-analysis/build-source.py
python out/run77-analysis/build-image.py
python out/run77-analysis/verify-container.py
python scripts/audit-fairlady-initial-var.py --output out/run77-analysis/initial-var-audit.json
```

审计命令重建元数据对比；36 文件哈希和提取命令另保存在本轮报告及
`initial-var-extract-command.json`，再次审计会重新生成不带文件内容哈希的基础报告。

已通过七项 ADT 回归、四项 Data 审计回归、服务探针 ASan/UBSan、实际 framebuffer/panic 布局、
源和预链接 ARM64 物理入口对齐、独立镜像回读。
原 RELEASE DarwinBoot PE 的 SHA256 为
`74d7ff2781bdfd051adeed13512315233619e9ba0d0ac1d898497ac5124535ed`；
执行其准确 ARM64 ADT parser 后，新树被完整接受、RAM/trust 占位正确，三个非法内存负控被拒绝。
DEBUG 构建组件哈希不匹配，测试拒绝使用，未替换任何固件。

相对 Run 76，实际镜像仅 kernel（版本标记）和 ADT 改变；ADT 差异仅为上述身份属性。
Run 36 正确 Shim/UEFI/DTB/signature、参数、原 trust、RAM 种子、全部硬件节点不变。
报告没有声称运行时 MobileGestalt 答案或 XPC 已验证。

```text
UniXNU-fairlady-run77-ios-identity-boot.img
75,857,920 bytes
SHA256 bc79a1dcf32729b48a0e5f5cf69b7c3c3ba29253cafe7f814498b7ece7d37137
source kernel db29b04afc450d860e18fd589d9c426c301e2e61038b63fa6c33241b44d08ecd
prelinked     2e6d78689d7b358803d88e741ea0a10601a55dc178da6ad84abf7e1340f253c4
```

## 下次实测

父目录临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run77-ios-identity-boot.img
```

约 30 秒拍完整面板或实际新界面，重点比较原错误 51、BB/SB 是否继续退出，
以及 backboardd 是否成为显示客户端。stage=10、FDR 打开、普通监听对象非空，
都不能替代主 CADisplay 存在或合成器首帧的独立验收。
若身份修正后仍为原错误，下一主线按本次已审计清单做受控、保留权限的原始 Data 初始化，
不再先增加重复诊断或猜目录；当前 Data 等价性仍明确未完成。

## Run 77 实机补记：2026-10-28

照片 `2026-10-28-12-53-11-754.jpg`，SHA256
`843f7cab921cd166d649603fa3851a7c7da2429e2af77fd3ef370e47ec7259ed`：
普通 userListener 仍为 `normal=1 permanent=0 e=0`，三线程，C1/C2 未采到符合条件者。
BB 首次 PID 56/SIGABRT，SB 首次 PID 25/SIGTRAP，错误仍是
`MCM p=56 error=51 at=1c0f16a08`。
本次 cache slide 为 `0x33178000`，该调用点仍归一化为 `0x18dd9ea08`；
主线程 PC `0x1f5789030` 仍归一化为 mach_msg2 的 `0x1c2611030`。

因此 **已交付的身份修正没有解除观测到的错误**；不能宣称身份是错误 51 的唯一根因。
本图没有采集运行时 MobileGestalt 答案，也没有新的 BB/SB 故障栈或 UI 首帧证明。
保留正确的软件身份，下一轮按已审计原始清单实现 RAM Data 基础初始化，
见 [Run 78](run78-initial-var.md)。字段与归一化核对保存在
`out/run78-analysis/run77-observation.json`。
