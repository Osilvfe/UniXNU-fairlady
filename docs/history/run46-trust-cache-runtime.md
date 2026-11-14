# Run 46 trust cache runtime 初始化修复

## 根因

Run 45 已完成根认证、根文件系统与 SystemOS 挂载，并进入 launchd 的
`load_machfile()`。随后 panic 报告：

```text
Taking non-sleepable RW lock with preemption enabled
lock=0xfffffff00b9259f8 caller=0xfffffff00b5c94cc state=0x0
```

该锁是 `_trust_cache_rt_lock`，调用点是 `_query_trust_cache+0x70`。
`state=0` 表明锁尚未初始化。Run 45 的 `startup.o` 使用
`XNU_NATIVE_TRUST_CACHE=0`，因此 BCM2837 构建跳过了
`trust_cache_runtime_init()`，launchd 首次查询 trust cache 时访问了全零 RW lock。

## 源码修复

`configs/fairlady_defconfig` 启用：

```text
CONFIG_XNU_TRUST_CACHE_RUNTIME=y
```

构建器将该设备配置映射为
`startup.o_CFLAGS_ADD=-DXNU_NATIVE_TRUST_CACHE=1`。上游
`native-trust-cache-runtime.patch` 因而在 BCM2837 的
`kernel_bootstrap_thread()` 中保留以下调用：

```text
0xfffffff00b1388ac  bl _trust_cache_runtime_init
0xfffffff00b1388b0  bl _load_static_trust_cache
```

Run 45 的 RW-lock 诊断补丁未用于 Run 46；新内核中不存在其 panic 字符串。
本次没有恢复固定绝对偏移的旧内核 patch。

## 构建与验证

- 源码内核 SHA256：`53b43487dd6a4edab9d26b28d75fc3195503b0e8ae53a9b953d8a4d58c2467d7`
- VerifiedRoot bundle 使用 395 字节 `VROOTKEY` anchor；OS 与 SystemOS 的真实 manifest 经 C/OpenSSL `vr_open()` 均返回 `VR_OK`。
- 预链接候选含 15 个组件与 30,259 个 bindings，SHA256 为 `40081ed9fa17b83c9365830045e5bd0958b22b481753e786ac0a56b54331bdb4`。
- 上游 emitter 的 `instruction_relocation_complete`、`abi_qualified`、`register_dataflow_qualified`、`loadable` 与 `runtime_qualified` 均原样保持 `false`。
- FAT32 `fsck.fat -vn` 通过，共 8 个文件；除内核和启动参数配置外，其余文件逐个哈希不变。
- 固定 BootShim、UEFI FD 与 DTB 的 SHA256 分别保持 `d5f4fee5...7505e8`、`a3d0dc35...e1047b`、`25369405...0870b`。

## 实机候选

```text
UniXNU-fairlady-run46-trust-cache-runtime-boot.img
80592896 bytes
SHA256 9ace528cecf13ccfcf1a36ec6e72ef10668a4125448669428a164f122f593f8a
```

只使用临时启动：

```sh
fastboot boot UniXNU-fairlady-run46-trust-cache-runtime-boot.img
```

镜像尚未实机验证，报告保持 `hardware_tested=false`。启动后应确认是否越过
`exec load_machfile enter`，并记录首个新 panic 或最后一屏日志。
