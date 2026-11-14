# Run92：21H461 配套 boot 与隔离 RAM Data

## 产物与配对要求

```text
/home/osilvfe/Documents/dev/UEFI/UniXNU-fairlady-run92-21H461-boot.img
83,374,080 bytes
SHA256 2065f5baa77eef9a074d57b5037b55146c38c8a6c439de0b38652dc9d7f6bda5
```

必须配合 [Run91](run91-matched-userland.md) 的原始 iPadOS 17.7.11 / 21H461 根盘：

```text
/home/osilvfe/Documents/dev/UEFI/out/dual_sys/21H461/unixnu-root-21H461.img
9,382,658,048 bytes
SHA256 fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093
```

本轮没有连接、刷写或启动手机；最近实测仍是 Run90 / 20H392。**不要将 Run92 直接启动在
旧 20H392 根盘上，也不要刷入新根盘后继续用 Run90。** 新 boot 本身不会更新根盘。
这只是版本对齐的实验产物，不证明此前 LaunchServices 等待、空白 UI 或所有 ABI 问题已经解决。

## 源码与输入变化

- XNU 10063.141.1 源码重编相关对象、完整重链接，预链接仍使用原始 21H461 的 28 个组件；
  没有对 Apple 用户态应用指令 fixup、停服务、创建 Setup 完成标记或伪造数据库。
- Mach registered-port 恢复原生 17 三端口接口：`XNU_IOS16_REGISTERED_PORTS=0`，重新生成并
  编译真实 MIG task server。IOUserClient 的 `XNU_FAIRLADY_DISPLAY_IOS16_ABI=0`；从显示库
  移除 `Ios16DisplayBridge.o`，不再把新用户态交给旧 wire 转换器。
- 新 `Native17Wire.cpp` 只显示真实 RPC 次数、最近 selector 和返回值，不转换请求或伪造成功。
  HUD 使用 `ABI17 rpc=… sel=… rc=…`，不是旧 `ABI5 n/map/reject` 含义。
- 新 OS/SystemOS UUID 与原始 trust bundle 已嵌入；使用既有 owner key 对两个新只读窗口生成
  真正签名的 VerifiedRoot 策略，复用原验证运行时，不绕过根认证、签名或真实 Sandbox。
- ADT 软件身份为 `iPad7,1 / J120 / pad`、scale=2；物理 compatible 仍为
  `oneplus,fairlady / qcom,sm8850`。真实 owned memory 仍是 512 MiB，不扩大虚假内存、不关闭 jetsam。
- 初始 `/private/var` 重新取自同版原始 OS：205 项，165 目录、39 文件、1 符号链接，
  文件内容合计 611,715 字节，保留原 uid/gid/mode/link。解压后的内容逐项校验，BSD 压缩元数据
  未复刻，与既有 bootstrap 约定相同；不是沿用 20H392 的骨架或数据库。

## Data 与写盘边界

本轮刻意回到**独立 32 MiB 原始 APFS RAM Data**，每次重启清空，用于隔离系统版本变量。
不读取或迁移 Run90 的旧 overlay、LS 数据库、完成 marker，也不自动重置它们。
逻辑卷 UUID 为 `D066CE9B-05DF-501F-A66E-BD25A79AFD11`，seed SHA256 为
`8aab782c999aea7d4b3c67c596f5a708e84314c3df51fd39eb450ef42a08b976`。

`sheng-data-persist=0`，UFS 物理 store/log/export 写入与同步在源码中拒绝，旧完整窗口扫描关闭；
原始 dense RamBlock 仍提供真实可写 RAM I/O。不使用未经当前 FD 验证的 PackedRAMDisk 路径。
保留用户此前接受的无 SEP 临时环境与 `-apfs_shared_datavolume`；无密码/数据加密保护，
不导入 keystore 状态替身。32 MiB 容量仍是 bring-up 限制，不保证足够完成所有服务冷初始化。

**“Run92 不打开旧 overlay”不等于“刷根盘会保留旧 overlay”。** `fastboot flash unixnu`
可能先擦除整个分区，即使新根文件本身没有覆盖旧 Data 偏移，也不能承诺旧数据幸存。
需要保留 Run90 现场时，应先完成可恢复的旧 unixnu 备份，再由用户决定切换。没有正常卸载路径，
不要把此前一次强制重启恢复证据当作任意断电一致性保证。

以下仅供用户在确认备份/恢复方案、接受旧 Data 可能丢失后手动执行；本轮未执行：

```sh
fastboot flash unixnu /home/osilvfe/Documents/dev/UEFI/out/dual_sys/21H461/unixnu-root-21H461.img
fastboot boot /home/osilvfe/Documents/dev/UEFI/UniXNU-fairlady-run92-21H461-boot.img
```

回归 Run90 时必须恢复相应旧根盘；只换回旧 boot 不构成回滚。

## 拼接与离线验收

沿用固定 SHA256 的 Run36 基线，不更换 UEFI。Android v4 header 除 kernel 长度外保持相同，
gzip 内仍是 `BootShim + UEFI FD + FAT`，其后是原 DTB、对齐填充和原尾部签名块。
保留签名块字节并不代表修改后 Android 镜像通过 OEM 签名认证。

| 不变项 | SHA256 |
| --- | --- |
| BootShim | `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8` |
| UEFI FD | `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b` |
| DTB | `253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b` |

预链接内核为 125,231,104 字节，低于当前 DarwinBoot 的 128 MiB 文件上限。已独立回读最终
boot/FAT 的 kernel、trust、seed、ADT、配置，核验软件身份、真实内存、卷 UUID 和参数；
两个签名策略与全部逐块哈希重新对照实际新根盘，OpenSSL 验签并核对最终内核嵌入字节。

验证入口：

```sh
python patches/run92/test.py
python patches/run92/verify.py
python drivers/BootProgress/Test/early-alignment.py out/run92-build/fairlady/kernel/kernel.macho --report out/run92-analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/run92-prelink/kernel.prelinked.macho --report out/run92-analysis/early-prelink-alignment.json
```

- ASan/UBSan：实际 205 项 bootstrap、15 项 VFS 失败注入、权限/内容/链接、禁止覆盖与引用平衡；
  实际原生 MIG checker 接受三端口、拒绝旧格式/坏长度/坏描述符；真实 Native17Wire 格式和边界。
- 从本轮实际 console 源码生成隔离 fixture：字体解码、14 行 HUD 限界、RAM 状态行、无变化不重画、
  fault/退出显示与紧凑 panic 优先级。HUD 布局测试使用模拟计数，独立 observer 测试执行实际实现，
  二者都不等于实机 RPC 或合成器成功。
- 复用 Run88 只读验收器对本轮实际 ARM64 内核运行 7 项写/同步拒绝入口，覆盖 mode=0/1/2/99，
  不进入 transport；190 槽 UFS 绑定、原始 RamBlock、28 项预链接组件与已记录源码/复用输入哈希通过。
- 源内核与最终预链接内核的 MMU-off 入口实际指令均通过对齐检查，均完成 framebuffer 写入。

报告在 `out/run92-analysis/`，最终容器信息在 `out/run92-image/boot.json`。
源码构建入口是 `patches/run92/prepare-inputs.py`、`build-source.py`、`build-image.py`；
依赖已保存的 Run69/78/82/87/89/90 输入、用户目录工具链及 Run91 原始 Apple 输入，不是独立 SDK。
已有最终内核/boot 拒绝覆盖，勿为验证重复构建。源码与小型报告归档为
`out/run92-analysis/run92-source-and-reports.tar.gz`，不包含私钥、系统大镜像或整个块哈希表。

预链接 `instruction_relocation_complete / abi_qualified / register_dataflow_qualified / loadable /
runtime_qualified` 仍为 false；没有实机运行资格或首帧证据。

## 下一次实机采集

先确认实际刷入的根盘为 21H461，再拍顶部 `RUN92 / 21H461` 及完整 HUD：

1. `21H461 DATA RAM s=4 e=0 init=205 W=OFF` 表示本轮同版 bootstrap 完成，不表示 LS 已完成。
2. `ABI17 rpc/sel/rc` 与 copy/retire/sample 是否变化；不能只用 copies 非零证明非空白画面。
3. 若 panic，保留完整紧凑屏；旧 20H392 cache 固定地址诊断有 UUID 门控，不能套用旧符号偏移解释新 cache。

RAM Data 每次冷启动都会重做初始化；本轮目的先排除混版，不承诺 UI 出现时间。
