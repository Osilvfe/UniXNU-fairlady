# Run 55：复用上游 owner boot-manifest 实现

## 最近实机结果

Run 54 照片 `2026-10-26-18-15-47-095.jpg`：

```text
mount[3] exited -- no exit reason available -- (signal 0, exit status 66 )
handoff=0x20000000 kernel=0x20000000
available=0x10c16 critical=0x1999
16K blocks=0x28b79 ready=0x2b
UFS reads=0x615d failures=0
```

这已越过 Run 53 的 inheritance-port 失败。当前 panic 来自
`proc_handle_critical_exit()` 对关键子进程非零退出的处理，不是 mount 被签名杀死，
也不是 PID 1 旧的 LIBXPC 错误。时区 ENOENT 不是此处已定位的退出分支。
照片 SHA256：`c9306879eadeb2f8f78725142300b8ef09bb4f91adfcd719bc05df2a0a9d538f`。

## 本机原始 mount 取证

从实际 20H392 OS 窗口只读提取 `sbin/mount`，未使用上游的 iPadOS mount 替代。

```text
mount: 91,952 bytes
SHA256 ac55c4c7d200d0153cc266b39d69d4d771a9707ac91eefec94f83eb2522364df
```

原始指令中的相关路径：

- `0x100004a2c`：通过 IOKit 查找 `IODeviceTree:/chosen`，读取 `boot-manifest-hash`。
- 属性缺失时输出 `failed to get boot-manifest-hash` 并返回 ENOENT=2。
- `0x100005fcc`：mount phase 的内部函数调用上述 reader，返回非零进入 `0x10000611c`。
- `0x10000682c`：生成 `failed to get boot manifest hash - %s`，经 `sysexit_np` 调用 `errx`。
- 48 字节属性读取成功则转为大写十六进制，继续原始 phase 逻辑。

Run 54 的实际镜像 ADT 不含 `boot-manifest-hash` 或 owner-domain 属性；
`XNU_OWNER_BOOT_MANIFEST` 的编译模式为 0，未启用内核端发布。
上游 `check-mount-phase-checkpoints.py` 已有 `mount -P 1` / 缺失属性 / 退出 66 的取证，
但其 userspace 不同，不能直接代替本机参数或 stderr 记录。

`test-fairlady-mount-manifest.py` 执行上述本机 mount 的真实 ARM64 指令：
属性缺失返回 2、chosen 缺失返回 2、48 字节属性成功、容量不足返回 22，
并验证 phase 的缺失输入路径到达 `errx`、有效输入继续。
CF/IOKit 调用及 `sysexit_np(ENOENT)=66` 映射为显式合成委托，未执行整个进程或真实内核 RPC。
本轮没有采集实机 mount stderr，因此“缺失属性解释该失败”仍需 Run 55 实机回归验证。

取证保存在 `out/run55-analysis/mount`、`mount.disassembly`、`mount-manifest-test.json`。

## 唯一运行时选择变更

设备配置增加：

```text
CONFIG_XNU_OWNER_BOOT_MANIFEST=y
```

直接复用现有 controller 的上游 `offline-owner-boot-manifest.patch`，不新增同功能本地内核补丁。
补丁 SHA256 为 `840a73448459b0ddad1ad7d8525ffb3bd0826d58a7e732f8283a4222c2df175e`。

该源码路径在真实 OS/SystemOS 已只读挂载、owner 授权与根设备复查成功后：

1. 按实际 `dev_t` 和配置 UUID 重新绑定两个不同的已认证卷。
2. NativeUfs 对已认证的完整签名 manifest envelope 计算 SHA-384，不包括分配填充或 key。
3. 对 domain、卷角色和两个 digest 进行规范编码，再计算 SHA-384：

```text
SHA384("VerifiedRoot.OwnerBootSet.v1\0"
       || 0x01 || SHA384(OS envelope)
       || 0x02 || SHA384(SystemOS envelope))
```

4. 在 `/chosen` 同时发布 `owner-boot-manifest-domain` 与 48 字节 `boot-manifest-hash`，
   用真实内核 `IOGetBootManifestHash()` 读回比较。
5. 遇到现有 hash/domain、卷不匹配、分配失败、发布/读回失败即拒绝；不覆盖固件身份。
   部分发布失败会回滚自己创建的属性；mount 准备失败保留 EAUTH，不提前继续 dyld startup。

本次的预期 owner boot-set SHA384：

```text
bac389cd9f7eb38099ee875b984e4970d01c15d1394c98591783e180311295ec7e278a360b4a4f79c76aaf7eb10f7f78
```

这是开发 owner 域的 image-set 标识，**不是 Apple personalized boot-manifest**。
没有向 ADT 写入随机或冒用的 Apple hash，没有修改原始 mount/launchd、伪造退出成功、
禁用关键进程 panic、放宽签名检查、添加 Data 卷或开启无关 Sandbox/图形组件。
两个签名 owner manifest 与 Run 54 逐字节一致，原始 20H392 trust bundle 不变。

## 构建与验证

独立 `out/run55-build`，从干净 feed 重编，不复制旧 object。
controller 为保留本机修改的 `eb4405b`，XNU revision 仍为
`d8b80295118ef25ac3a784134bcf95cd8e88109f`，专用工具仍在用户目录。
最终 kernel 构建退出码为 0；实际 `IOKitBSDInit.cpo.json`、`kern_exec.o.json` 均确认
`XNU_OWNER_BOOT_MANIFEST=1`，内核含发布函数、状态、hash 及 NativeUfs digest helper。

专项验证：

- 真实上游 publisher 源码的 C++/ASan/UBSan 测试；使用实际 signed manifests 与 OpenSSL SHA384。
  正控及 12 个拒绝场景通过，覆盖同设备、认证失败、缺 chosen、既有身份冲突、分配/发布失败、
  读回长度或字节错误，检查回滚与内存释放；IOKit 模型为合成，不冒充真实内核发布。
- 检查 envelope 版本、精确长度与真实卷 UUID；不同 domain、角色或顺序不能复用原 digest。
- 联合根测试覆盖 union/nonunion、manifest 开/关，发布失败必须拒绝 startup，保留原有只读/授权/根图检查。
- Run 54 registered-port 兼容测试和真实 MIG 检查器回归通过；cache observer、framebuffer/panic 入口通过。
- 4 项 ADT、11 项配置、7 项 trust/打包、12 项内核特征测试通过；实际 ARM64 ADT parser 接受 512 MiB 树并拒绝三个异常尺寸。

镜像核验：

- 15 个原始 Apple 组件、30,259 个 bindings；源码可执行段在预链接后逐字节不变。
- 独立解析实际 Android v4/gzip，Run 36 Shim、UEFI FD、DTB、boot signature 完全不变。
- 独立提取全部 FAT 文件，与 Run 54 相比，**只有内核文件内容不同**。
- 原始 trust、ADT、启动参数、精简日志不变；仍为真实 512 MiB、无 probe=12、无 spam。
- FAT32 检查通过，内核 116,375,552 字节，低于 128 MiB 读取上限。
- 五项预链接资格保持 false；`hardware_tested=false`、`hardware_publication_observed=false`。
  本轮没有宣称 mount 已在实机成功、系统可启动或 UI 可用。

记录集中于 `out/run55-analysis/`：`feature-inputs.json`、`boot-manifest-test.json`、
`mount-manifest-test.json`、`container-validation.json`、`firmware-parser.json`；
构建日志在 `out/run55-build/fairlady/logs/`，打包报告在 `out/run55-image/boot.json`。

已有工作区重建使用 [Run 54 环境设置](run54-ios16-mach-ports.md#已有工作区的构建入口)，
将 kernel 命令目标改为 `--out out/run55-build`；不要覆写旧轮次。
该命令不负责独立预链接或 boot.img 打包；完整现场依赖见[交接保留清单](status-through-run92.md#构建现场与保留项)。

## 产物与下一次实测

```text
source kernel SHA256
4cbb8b34872eabbf0623554315c2aab5d5bb671e311184a205ddfaab50d53a17

prelinked kernel SHA256
82b3d6ea87cf98da3773c4658623eb11d186ca6b2ab19deba98d8398b6e978a5

UniXNU-fairlady-run55-owner-boot-manifest-boot.img
80,654,336 bytes
SHA256 9db1465c947fc738a687514e4cac389ddebe62f6e7072919d43d7bed61b510f8
```

从父目录临时启动，不写任何分区：

```sh
fastboot boot UniXNU-fairlady-run55-owner-boot-manifest-boot.img
```

重点看 mount[3] / status=66 是否消失，记录新的 panic 原文或最后阶段。
若转入 Data、时区只读、keybag 等后续问题，应保留其真实失败，不能据此关闭保护或假称 UI 已成功。

## 实机结果（2026-10-26 19:37）

照片 `2026-10-26-19-37-52-043.jpg` 已不再停于 mount[3] / status=66，
新的内核 panic 为：

```text
vnode_rele_ext: ... usecount -ve : -1. v_tag = 0, v_type = 8, v_flag = 84801
@vfs_subr.c:2692
caller=0xfffffff00b30cb1c
```

该地址符号化为 `vnode_rele_internal`。源码是在 vnode usecount 递减前已小于 1 时拒绝，
`v_type=8` 对应 VBAD。说明当前阻塞属于 vnode 引用/生命周期失衡，
但 caller 仍位于检测函数自身，尚不能据此认定是哪一处调用多释放，不能直接屏蔽 panic。

现场仍为 handoff/kernel=512 MiB、ready=43，UFS failures=0；
available=0x12516、critical=0x1999，不是之前的低内存 jetsam。
PID 1 记录已出现 `/usr/libexec/cc_fips_test`、`/usr/libexec/keybagd` 的成功 stat。
这些只证明路径探测，不证明 FIPS 测试、keybag 初始化或相关进程已成功完成。
照片未直接显示发布的 boot-set digest，因此仍不冒充该值的实机读回抓取。

启动进度已到原始 launchd 的早期用户态初始化。可写 Data、keybag、常驻系统服务、
iOS 图形合成/显示、触控及 SpringBoard 仍需分别验收；当前屏幕控制台只是 framebuffer 诊断。
不能把越过 mount 停止点解读为只差一个 panic 就能显示锁屏，也不能给出可靠百分比或工期。

后续 [Run 56](run56-vnode-ref-trace.md) 增加错误分支的真实调用栈和进程/系统调用现场，
保持当前所有权/回收及保护逻辑不变；它是进一步修复所需的定位版，不宣称已修好此 panic。
