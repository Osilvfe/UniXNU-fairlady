# Run 73：补齐原始服务家目录

Run 72 已将真实异常定位到：
`NSURL fileURLWithPath:` ← `BSSystemContainerForCurrentProcessPathProvider libraryPath`
← `cachesPath` ← backboardd 原始 `0x10001d854`。
这不是图片资源缺失，亦不是 RenderOverlay 保存入口；SB 的主 CADisplay 断言仍相同。
照片、原始 12 项地址与准确 UUID 的对应记录见 `out/run73-analysis/run72-throw-stack.json`。

检查发现：上游 Data fixture 先复制原 OS 的初始 `private/var`，再加运行目录；
本机从全空 APFS 开始，仅建了 32 个目录，漏了原盘的服务家目录。
原始 `/private/etc/passwd` 本身已有 `_installd` 和 nobody，不是缺少用户记录。
原始 ContainerManagerCommon 会验证 passwd 对应的家目录，缺失时保存空的有效 home URL，
启动入口也有家目录存在性检查。当前尚未采到具体容器请求的错误码，
因此不能声称目录遗漏就是该请求失败的唯一根因。

本轮仅补两个确认遗漏的原始目录，模式与 uid/gid 逐项取自原始 APFS 元数据：

| 目录 | 模式 | uid:gid |
| --- | --- | --- |
| `/private/var/empty` | 0755 | 0:3 |
| `/private/var/installd` | 0755 | 33:33 |

源码补丁为 `patches/run73/zzzi-owner-data-service-homes.patch`，仍受原 RAM Data 挂载验证和
`XNU_OWNER_DATA_SKELETON` 门控，目录数从 32 变为 34；不写真实设备分区。
原生 mkdir/lookup/setattr 的错误、同 mount 和非符号链接检查不变；已有目录不重置权限。
不伪造 container UUID、元数据、资源、用户记录、密钥或 Setup 标记，不改 Apple 用户程序。
让原始容器服务自己生成容器。

为避免失败后只见 BB 的次级异常，原来的 XP 退出行改为 CM，汇总
`containermanagerd` 和 `containermanagerd_system`，保留首个非正常名字退出。
这是原始退出状态采样，不是服务健康证明；CM 没有采到退出也不能证明服务已就绪。
无额外屏幕行、无逐事件绘屏，BB 的抛出栈和 SB 记录继续保留。

独立复制当前 XNU 的 `kern_exec.c`，仅加两条目录，源码重编该对象和控制台，再完整重链接；
Run 69 原有对象未改动。controller 同步加入补丁和逆序卸载接线，避免仅存在临时 build tree。
命令、复用输入哈希与结果见 `out/run73-analysis/`；本轮仍暂缓大型归档。

相关检查通过：34 目录初始化的权限/错误路径、CM 退出计数、原抛出栈解析、实际 framebuffer 布局，
源/最终预链接内核的实际 ARM64 物理入口对齐，以及封装回读。
相对 Run 72 仅 FAT 内 kernel 改变；正确 Run 36 Shim/UEFI/DTB/signature、启动参数、
ADT、原始 trust、RAM Data 种子和 512 MiB owned window 均不变。
本轮是目录修正候选，尚待实机确认是否解除空路径，不声称已进入 UI。

```text
UniXNU-fairlady-run73-service-homes-boot.img
75,857,920 bytes
SHA256 81b9fda8175458965a2717c9da6dfda1a04a12dd38485d74efc49c6ce773940c
source kernel b0d83461b43f6778560eebc739b9d8585a4869a1c8da39d0891446cbcce7e0b7
prelinked     2ecb2349ff6608d6d445472e3ee03ab00ac8c6cd06623a0303f163eddf931587
```

父目录临时启动：

```sh
fastboot boot UniXNU-fairlady-run73-service-homes-boot.img
```

确认 RUN73 后拍完整固定面板，尤其 CM 行和 BB 区；不用等到数百秒，也不 flash。

## 实机补记

`2026-10-27-23-38-12-312.jpg` 确认 RUN73；12 项 BB 抛出栈在扣除新 slide 后与 Run 72 完全相同。
补目录没有解除空路径。CM 为 `X=0 E=0`，不能据此推断 daemon 存活或未启动。
后续不再猜目录，改为有界采集原容器错误码与 daemon SVC 观察；见 [Run 74](run74-container-error.md)。
