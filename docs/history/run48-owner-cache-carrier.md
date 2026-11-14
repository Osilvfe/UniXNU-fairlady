# Run 48 owner cache carrier

## Run 47 结论

Run 47 已通过 launchd 的 MAC exec policy 和 `proc_process_signature()`。当前 panic 为：

```text
Library not loaded: /usr/lib/libSystem.B.dylib
Reason: tried: '/usr/lib/libSystem.B.dylib' (no such file, no dyld cache)
```

SystemOS mount 已成功，UFS failures 为零。Run 36 的 syscall 采集还证明相同镜像中的
`/private/preboot/System/Library/Caches/com.apple.dyld` 和主 cache 文件可以打开；因此
不能把本次错误重新解释成 USB、外层拼接或路径不存在。

Run 47 没有保留逐 syscall cache trace，不能仅凭最终 dyld 文本断言具体 errno。当前受控
的下一变量是上游 `offline-owner-cache-carrier.patch`：XNU 的 shared-region 路径默认要求
cache vnode 与进程 root 在同一 mount，或位于系统预期的 Cryptex mount；fairlady 把已签名
SystemOS 独立只读挂载到 `/private/preboot`。

## 源码修复

`CONFIG_XNU_OWNER_CACHE_CARRIER=y` 启用上游 carrier 路径。只有以下条件全部满足才接受
独立 SystemOS cache：

- process root 必须仍是 `rootvnode`；
- OS 与 SystemOS 必须是不同的只读 APFS mount；
- 两个 mount 的 dev_t 必须分别匹配 signed owner policy 中指定的 OS/SystemOS UUID；
- cache 必须是精确 dyld cache 目录的直属普通文件；
- OS root device 必须再次通过 `native_verified_block_root_authorized()`。

上游补丁仍把 sheng 的 OS/SystemOS UUID `04769D26…` / `8846FE78…` 写死，直接启用会让
fairlady 必然走 reject。Run 48 的晚应用源码补丁
`zzzc-owner-volume-identities.patch` 将它们改成显式配置：

```text
CONFIG_XNU_OWNER_ROOT_VOLUME_UUID="DADD93F8-DBBF-4B17-A1DF-0F11E64172F7"
CONFIG_XNU_OWNER_CACHE_VOLUME_UUID="96096B28-B6DC-4BC7-9D3A-2632A0FE53F1"
```

两者与 Run 47/48 VerifiedRoot policy report 的真实卷 UUID 一致。补丁没有放宽只读、APFS、
路径、设备或 owner 验证，也没有使用固定绝对偏移的二进制 patch。

## 构建与验证

- 源码内核 SHA256：`96d9b79a803c7d4270ae62488419ce987b8aa00dc6c2c3712cc7178494f5482d`
- VerifiedRoot archive SHA256：`82b7a08b78330ea3536dab0cd8c90399d398d0e968716d1a275a7b1496b221db`
- `vm_unix.o` compile record 含 `XNU_OWNER_CACHE_CARRIER=1`、负控为零，并强制包含生成的双卷身份头
- 内核只含 fairlady 的 `DADD93F8…` / `96096B28…`，不含 sheng 或 wrong-UUID 字符串
- `_native_owner_cache_carrier_accepts`、`rejects`、`root_device` 与 `file_device` 均已链接
- 预链接候选含 15 个组件、30,259 个 bindings，SHA256 为 `72b69c6314f0b7a26321bff0cc4b0232ece48b764f775a96e0dedb333f6ce41c`
- 上游 emitter 的五项资格保持 `false`，原组件 executable bytes 未改
- FAT32 `fsck.fat -vn` 通过，共 8 个文件；提取内核与输入逐字节一致
- Shim、UEFI FD 与 DTB 固定哈希保持不变；8 项配置测试与 12 项内核特征测试通过

## 实机候选

```text
UniXNU-fairlady-run48-owner-cache-carrier-boot.img
80592896 bytes
SHA256 5bcacb94fde2722c3cd35afffb4309966ed95be3e96077f66840b19679f7b863
```

只使用临时启动：

```sh
fastboot boot UniXNU-fairlady-run48-owner-cache-carrier-boot.img
```

启动参数仍为 `sheng-pmgr=2 native-ufs-diagnostics=1 native-ufs-probe=12`。镜像尚未实机
验证，`hardware_tested=false`。若 carrier 生效，namespace 6 的 `no dyld cache` 应消失；
记录随后出现的首个 panic 或最后一屏，不预设 launchd/UI 已成功。

## 实机结果与诊断边界

照片 `2026-10-26-15-07-13-168.jpg`（SHA256
`b9051cd96f06535a7d10852a61eeed647533e13d2668697706eac9a547192eda`）仍显示
namespace 6 / subcode 1 和 `no dyld cache`。MAC override 与进程签名检查均已完成，
UFS reads 仍为 `0x145`，failures 为零。

这张照片没有 carrier 调用计数或 cache syscall 返回值，因此尚不能证明故障位于
shared-region policy，更不能认为 Run 36 的缓存签名错误已经在实机通过。此前开启
carrier 的假设未能解决本次故障。Run 49 保留 Run 48 行为，增加源码 syscall 观察和
panic 状态回放，以定位缓存发现、签名注册与映射中的实际失败步骤。
