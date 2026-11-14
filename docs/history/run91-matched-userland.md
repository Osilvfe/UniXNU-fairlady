# Run91：匹配 21H461 的独立用户态镜像

## 本轮范围

用户要求构建与当前内核/预链接组件对应版本的用户态，排除 20H392/21H461 混用因素，
并询问是否存在 iPhone 版 21H461。本轮生成完整、未打用户态补丁的 OS/SystemOS 盘及原始
trust bundle；**没有生成配套 boot，没有刷手机，也没有覆盖 Run90 的系统盘或 Data。**
后续 [Run92](run92-matched-boot.md) 已完成配套 boot 和隔离 RAM Data 的离线验证，仍未刷手机/实测；
本页保留 Run91 发布时的范围与检查清单，配对启动请以 Run92 记录为准。
只有在配套启动配置和独立 Data 就绪后，才能进行版本对齐的实机对照；产出文件本身不证明
版本混用是此前 LaunchServices 等待或空白 UI 的原因。

21H461 是 iPadOS 17.7.11，当前所选苹果恢复包的 SupportedProductTypes 为
iPad7,1、iPad7,2、iPad7,3、iPad7,4，没有 iPhone。选用 iPad7,1 / j120ap Erase identity，
与当前原始 KernelCache 来源一致。原始 SystemVersion.plist 的 ProductName 仍写作
`iPhone OS`，这是内部字段，不能把它解释为存在 iPhone 版 21H461 恢复包。

## 产物

```text
/home/osilvfe/Documents/dev/UEFI/out/dual_sys/21H461/unixnu-root-21H461.img
9,382,658,048 bytes，约 8.74 GiB
SHA256 fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093
```

镜像报告为同目录 `unixnu-root-21H461.json`。不是 Android boot.img，也不是完整 IPSW；
它是 NativeUfs 使用的 SHNGROOT 双卷容器，不能执行 `fastboot boot`。
文件中的 OS/SystemOS 都保持苹果原始逻辑字节，没有应用上游的用户态指令 fixup、停服务策略、
Setup 完成标记或自制数据库占位。

| 窗口 | 字节偏移 | 原始逻辑长度 | APFS 卷 UUID |
| --- | --- | --- | --- |
| OS | `0x100000` | 6077580800 | `04769D26-2CA0-4825-B443-E2E5F88300F2` |
| SystemOS | `0x16a600000` | 3303014400 | `8846FE78-2910-4297-AF97-D59BB6F8FC16` |

两个卷的 APFS 实际块大小都是 4096。OS 窗口包含原始解码后的整盘/GPT，不是把 dmg 压缩文件
直接拼入容器。SystemOS 原本就是 raw APFS，逐字节复制。两个窗口保持 1 MiB 对齐、只读属性，
间隙与末尾填充为零，SHNGROOT manifest 的摘要位于 4064。

| 输入/窗口 | SHA256 |
| --- | --- |
| 原始 OS dmg `044-76040-038.dmg` | `3f99b859c9728379110b66657c7b15285bcb1925ad8b5726542e2cdcf8b1028d` |
| 解码后的 OS 窗口 | `e5634d04a8ac35f024845f583394e0a35deb26a04cb0c00286a8674e25a9a4f2` |
| 原始 SystemOS / 窗口 `044-76034-038.dmg` | `b4908cde41d23e6bc05e6af51a2c9eeb00cf0f863a6a18b1600c96a3fd70414f` |
| 原始 BuildManifest | `199fb5de41c26d86c080b4e8e402c40309c5f42e7bda18c210451b09bcb49bf7` |
| 当前原始 KernelCache | `f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7` |

原始恢复包来自当前上游 OS profile 指定的 Apple CDN：

```text
https://updates.cdn-apple.com/2025SpringFCS/fullrestores/122-77166/DCA6CFE8-90E9-4B92-880D-3DE171798E40/iPad_Pro_HFR_17.7.11_21H461_Restore.ipsw
```

本机按 HTTP Range 提取所需组件，不下载无关恢复内容。下载实现校验 206、Content-Range、
长度、ZIP 本地/中央目录成员信息、解压终态、CRC32 和固定 dmg SHA256；按组件保存可恢复块。
OS 是 ZIP_STORED，SystemOS 是 ZIP_DEFLATED，不能把 SystemOS 的压缩 ZIP 数据当 raw APFS。
组件还逐一通过所选 BuildManifest 的 SHA384 摘要核对。摘要匹配不等于验证 Apple 个性化签名，
没有禁用原签名或根盘校验来启动。

## 原始 trust 材料

```text
UniXNU-fairlady/out/run91-analysis/21H461-original-system.bundle
61356 bytes
SHA256 7416ca4f8377146626bb284e2133c76bee6cb4e3ee0af5d648b186235a7323a7
```

只封装同一 identity 的原始 StaticTrustCache 与 Cryptex1,SystemTrustCache payload，
分别 2478/76 项；没有增删 hash、改写模块或加入自制程序。bundle 哈希与 OS profile 白名单一致。
原始 trustcache IM4P 和 DeviceTree 也保存在 `out/ipsw/21H461/`，原始硬件 DeviceTree 仅为核对输入，
不会替换 fairlady 的硬件 ADT 或 UEFI。

## 为什么不能直接配 Run90

Run90 仍认证/选择 20H392 的卷 UUID、根窗口与原始 trust，并编入同版 initial-var、
iPhone X 软件身份和 iOS16 专用适配；它的持久化写入策略还固定旧根镜像长度。
仅刷入新 root 后继续启动 Run90，不能形成有效的同版对照。

配套 boot 必须单独完成并验证：

1. 为新两个只读窗口重建真正签名的 VerifiedRoot 策略，更新卷 UUID 与根匹配；不绕过认证。
2. 使用本轮原始 21H461 trust；保留正确 fairlady UEFI、BootShim、硬件 compatible 与真实 512 MiB 内存。
3. 软件身份改为匹配的 iPad7,1 / J120 / pad；重新核对 iOS16 专用 Mach-port、display wire 和
   固定 20H392 cache UUID/地址诊断，不能照搬旧版采样点或把新格式交给旧转换器。
4. 使用独立、同版初始 var 的可写 Data，不把 20H392 的数据库和完成 marker 接到 21H461。
   不自动重置或迁移现有 Run90 overlay，也不导入硬件密钥状态替身。
5. 独立回读最终 boot 容器并核对这些输入后，再安排实机 A/B 对照。

新 root 的字节末端远小于 Run90 Data 的相对偏移 `0xfbdffe000`，**仅按长度写入时**不与其重叠。
但 fastboot flash 可能先擦除整个 unixnu 分区，不能由“新文件不重叠”推导“刷写会保留旧 Data”。
因此本轮不提供无保护的 flash/dd 指令，不自动操作手机；后续写盘前需要明确备份与恢复方案。

## 检查与复现

新增默认独立输出的构建器 `scripts/build-fairlady-matched-userland.py`，不改变旧构建器的默认行为。
HTTP 代理按用户建议使用 7897，下载器与解码器均在用户目录运行，无需写系统目录或 sudo。

```sh
python scripts/build-fairlady-matched-userland.py --proxy http://127.0.0.1:7897
python scripts/test-fairlady-matched-userland.py
UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain" python out/linux-controller/scripts/unixnu/test_udif.py
python scripts/verify-fairlady-matched-userland.py
```

构建器拒绝覆盖已有输出/报告或未核对的 partial root。已有完整组件会重新检查 pin/CRC，
`--download-only` 可复核缓存、BuildManifest 摘要和 trust，不重建根盘。
复现依赖保留的 OS profile、controller 的 `udif.py`、用户目录 lzfse 和原始输入。

已通过：

- 六项新离线测试：版本/identity/重复选择拒绝、HTTP range 错误、stored/deflate 成员、pin 与缓存篡改、
  BuildManifest 摘要、禁止覆盖输出/错误窗口组合。
- 上游六项实际 UDIF 测试，包括 LZFSE、zlib/bzip2、raw、间隙与未知格式拒绝。
- 最终镜像独立全量 SHA256、两个窗口全量摘要、manifest、零填充、UUID、4K APFS 块核验。
- 从原始 OS 独立提取 SystemVersion.plist，实值为 17.7.11 / 21H461。
- 实际 NativeUfs RootLayout 的 ASan/UBSan 测试接受本镜像 manifest，原负控与 2048 次变异通过；
  这只是布局验收，不是根卷实机挂载或认证资格。
- 原 20H392 镜像两个窗口重新计算哈希仍相同；旧 Run90 boot 与 Run58 seed 的固定哈希也一致。

报告在 `out/run91-analysis/`，独立核验为 `userland-validation.json`，原始信任材料报告为
`original-trust.json`。本轮源码与小型报告归档为 `run91-source-and-reports.tar.gz`，不包含大体积
原始苹果卷或任何私钥。没有修改旧镜像、已发布 boot、内核、物理分区或既有持久 Data。
