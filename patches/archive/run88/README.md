# Run 88：只读存储窗口预检

用户已同意的下一次构建。详见 `docs/run88-store-readonly.md`。
设备源码在 `drivers/StoreProbe/`，独立 NativeUfs 源码 patch 默认关闭，
本轮显式开启，拒绝所有 store/log/export 写入和同步。不会改变现有 RAM Data 内容。

```sh
python patches/run88/build-source.py
python patches/run88/build-image.py
python patches/run88/test.py
python patches/run88/verify-source.py
python patches/run88/verify-container.py
python patches/run88/verify-abi.py
```

仅重编 UFS 与 console 后完整链接/预链接/打包。`build-source.py` 保存实际编译命令，
复用 Run 87 display、Run 86 syscall 对象及先前认证/initial-var/native 服务对象。
实际输入哈希在 `out/run88-analysis/{source-build,reused-link-inputs}.json`。
UFS 源码副本位于 `out/run88-build/fairlady/ufs-source/`，补丁用 `git apply --recount`，
从设备根目录显式指定 `--directory`，避免子目录调用意外跳过 patch。
构建器验证实际 include 已出现以及 patch 可反向检查；已有最终内核时拒绝覆盖。

pack 新增显式 `--allow-readonly-store-probe`，要求 mode 1、当前 RAM seed、
已链接源码 probe 与写入关闭标记；默认 RAM-only 打包限制保留。
独立容器回读核对唯一参数变化和正确 UEFI；运行时资格仍待实机。

仅用户手动 `fastboot boot`。不要 flash；本构建也无法通过改成 mode 2 开启持久写入。
