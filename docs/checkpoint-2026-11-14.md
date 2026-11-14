# 阶段性源码推送：截至 Run227

整理日期：2026-11-14。此提交保存本机长期积累的板级源码、历史补丁、测试、构建脚本与文档。
最新测试镜像仍为 Run227；本次没有生成新镜像或新增实机验收。

## 已取得的进展

- OnePlus 15T / fairlady / SM8850 已使用匹配的 iOS 21H461 用户态启动到 Hello；
  显示、按键及触控的适配过程和限制保存在逐轮记录中。
- 当前启动配置使用 4 GiB CPU RAM、1 GiB RAM Data 与 init208，保留已验证的 Run36 UEFI/BootShim 拼接链。
- A840v2 已推进到真实 CP、受限 2D、用户 BO、IOSurface 共享页导入及 GPU 扫描输出的分阶段验证。
  这些结果不能替代 Metal compute、系统 GPU 合成或 60 fps 的验收。
- Turnip 与 metal2vulkan 已进入探针；进程内 nanosleep 包装在 Run223 后实测返回正常。

## 当前阻塞与下一次观察

Run224 的实测行：

```text
r=0 | C2 O=1/0/0 L=1/1/0 S=0 A=0/1 D=0 None W=17/17/0 X=4/0
```

命令缓冲已交给调度器，曾发出唤醒通知，但未观察到调度器完成一趟或该命令缓冲的 Vulkan 提交。
唤醒通知计数不证明线程已恢复执行；零 completed-pass 计数也不能单独定位到某个提交函数。
驱动已有的 fence 成功记录可能属于初始化或先前工作，不能据此认定当前 compute 已完成。

最新实测为 Run226：逐秒进度可见，用户反馈 t=16 后停住并发生显示交接；
尚未取得最终阶段摘要。Run227 把 ST/SB/Q 摘要放入每一拍，等待实机反馈。
下一步读取阶段摘要定位调度器停点，再推进 compute → render → Metal 路径的 IOSurface 导入。
历史受限 2D 路径的 IOSurface 验证与当前 Metal 路径应分别判定。

## 保存范围与重建限制

- `patches/archive/` 保存早期源码补丁和九份小型源码包；`patches/run92` 至 `patches/run227`
  保存后续实现、参考来源、构建入口及回归测试。失败、撤回和诊断轮次仍保留其历史身份。
- `drivers/`、`scripts/`、`configs/`、`package/` 与 `board.toml` 保存板级集成，
  `unixnu.lock` 保存已解析的上游 revision。
- `out/`、`artifacts/`、顶层 `archive/`、Apple 输入、工具链、对象、照片、视频及私钥留在本机。
  此 Git 提交不能独立替代源码快照或构成从零可移植构建。
- 两个兄弟目录 `NativeUfs-fairlady`、`NativeAdreno-fairlady` 仍是组件导出准备目录，
  尚未初始化独立 Git 仓库；其沿革见 [组件记录](component-repositories.md)。
- `../UniXNU` 上游工作树另有本地改动，本次推送范围为 `Osilvfe/UniXNU-fairlady`。

## 本次检查

- `python patches/run227/audit.py`：编译源、冻结补丁、复用链接输入、指令与显示保留审计通过。
  该脚本打印的 Run221 标题是沿袭的旧字符串，实际审计目录为 Run227。
- `python patches/run227/audit-packed.py`：当前 boot/预链接与只读策略审计通过；
  报告中的实际预链接大小为 128,147,456 字节，128 MiB 余量为 6,070,272 字节。
  本页修正此前发布说明里沿袭的旧大小，不改历史镜像。
- `python scripts/test-adt.py`：10 项通过。
- `python scripts/test-fairlady-kernel-features.py`：12 项通过。
- 全部补丁索引检查发现四条既有摘要落后于文件；
  [索引刷新记录](checkpoint-2026-11-14-catalog.json) 保存更新前后信息。
  仅刷新索引，原 Run113/115 文件及发布快照未改。
- 待推送文件及九份源码包检查未发现私钥、访问令牌、镜像或编译二进制。

## 本机 Run227 发布物

```text
artifacts/current/run227/UniXNU-fairlady-run227-turnip-metal-boot.img
100257792 bytes
SHA256 9a10e06b43a3aee07ec0bc3300acccebc0a443a248f848f99efe57c731e21947

out/current/run227/analysis/source-snapshot.tar.gz
SHA256 e038a55d2427aed3dae99c53e1220b92be3e2f35a83dac6afa6a6cc790f5746a
```

以上发布物不随 Git 推送。实机只换 boot；当前物理盘写入仍为 OFF。
