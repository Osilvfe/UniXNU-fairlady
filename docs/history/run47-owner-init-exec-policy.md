# Run 47 owner-init exec policy

## Run 46 结论

Run 46 已越过未初始化的 trust-cache runtime 锁，并完成 launchd 的
`load_machfile()`。当前首个阻塞点是 `kauth_proc_label_update_execve()` 写入的
`imgp->ip_mac_return`，日志为：

```text
exec MAC policy REFUSED
```

该错误发生在 launch constraints 和 `proc_process_signature()` 之前。它与旧的
4K/16K 签名拒绝、UFS 路径和 Run 45 的 RW-lock 问题不同。

## 源码修复

`CONFIG_XNU_OWNER_INIT_EXEC_POLICY=y` 启用
`zzzb-owner-init-exec-policy.patch`。补丁只允许 PID 1 的 `launchd` 在以下条件全部
满足时清除这一次 `ip_mac_return`：

- owner cache 已到 stage 6，SystemOS mount 与最终 status 均成功；
- SystemOS 为只读并已通过 owner 授权；
- root recheck 成功；
- selected device 与实际 mounted device 相同且不是 `NODEV`；
- SystemOS device 再次通过 `native_verified_block_root_authorized()`。

原错误保存在 `_native_owner_init_exec_policy_error`，成功采用该路径时输出：

```text
exec MAC owner-init override
```

后续的 `ip_cs_error`、launch constraints 与 `proc_process_signature()` 保持原样。
本次没有恢复 Run 37 的全局绕过，也没有使用固定绝对偏移的二进制 patch。

新开关在 bootstrap compile-record pass 中临时置零，正式源码构建从 defconfig
恢复为一，避免 bootstrap 在 boot-progress archive 生成前错误触发依赖检查。

## 构建与验证

- 源码内核 SHA256：`f7c2a9b30f5bee48b8829412481bd076695e43f7b766565a55160e362c6edcb5`
- VerifiedRoot bundle 使用与 Run 46 相同的真实 OS/SystemOS manifests 和 owner key；archive SHA256 为 `97bfe9de327c4183de6b8933e4c634b82fffea3f11ac4a8090ef4503bc85537b`
- `kern_exec.o` 的 compile record 含 `XNU_OWNER_INIT_EXEC_POLICY=1`
- `startup.o` 的 compile record 含 `XNU_NATIVE_TRUST_CACHE=1`
- 预链接候选含 15 个组件与 30,259 个 bindings，SHA256 为 `b98702319e247a946cdeb9d918c0ab002e167e177761d0431219f2ce1434c140`
- 上游 emitter 的 `instruction_relocation_complete`、`abi_qualified`、`register_dataflow_qualified`、`loadable` 与 `runtime_qualified` 均保持 `false`
- FAT32 `fsck.fat -vn` 通过，共 8 个文件；提取的 kernel 与预链接输入逐字节一致
- 除 kernel 与 `unixnu.toml` 外，Run 36 FAT 中的文件哈希均未改变
- 固定 Shim、UEFI FD 与 DTB 的 SHA256 分别保持 `d5f4fee5...7505e8`、`a3d0dc35...e1047b`、`25369405...0870b`
- Run 45 的临时 RW-lock panic 字符串不存在

## 实机候选

```text
UniXNU-fairlady-run47-owner-init-exec-policy-boot.img
80592896 bytes
SHA256 58e60c2dc541e7c3c9ede770a9f6bcb43bfc0da0d0e1a33ca851e9ed34f10ee4
```

只使用临时启动：

```sh
fastboot boot UniXNU-fairlady-run47-owner-init-exec-policy-boot.img
```

启动参数保持 `sheng-pmgr=2 native-ufs-diagnostics=1 native-ufs-probe=12`，日志仍为
全屏、无 logo、从上向下覆盖。生成时报告保持 `hardware_tested=false`。

## 实机结果

2026-10-26 的照片 `2026-10-26-14-52-26-651.jpg`（SHA256
`af5055ecb86b80c15ec0fe780c8184419ab314cd02d7d552d96da1cd53ae3205`）确认：

- `exec MAC owner-init override` 已出现；
- `exec process signature entered` 与 `exec process signature accepted` 已完成；
- UFS reads 为 `0x145`，failures 为零；
- 新阻塞是 namespace 6 / subcode 1：dyld 无可用 shared cache，因而找不到
  `/usr/lib/libSystem.B.dylib`。

因此 Run 47 修复有效，后续不应回退到全局 exec 绕过或旧 4K/16K 签名二进制补丁。
