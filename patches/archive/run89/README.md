# Run 89：完整窗口只读扫描

详见 `docs/run89-store-fullscan.md`。新增默认关闭开关 `XNU_FAIRLADY_STORE_SCAN`，
本轮与 Run 88 只读配置一起显式启用。扫描在独立线程中运行，根发布入口不等待。
不新增二进制补丁，不开启物理写入，不恢复 overlay 页。

```sh
python patches/run89/build-source.py
python patches/run89/build-image.py
python patches/run89/test.py
python patches/run89/verify-source.py
python patches/run89/verify-container.py
python patches/run89/verify-abi.py
```

构建器复用 Run 88 流程，输出独立的 Run 89 目录，并继续使用
`patches/run88/read-only-store.patch`；编译前验证 patch 已实际应用及可反向检查。
实际 UFS/console 命令包含两个显式开关；其余对象按哈希复用。
完整扫描和实际 worker 的主机用例在 `drivers/StoreProbe/ScanTest.cpp`，
扫描中及非零完成的实际 HUD 用例在 `drivers/BootProgress/Test/scanout-hud.c`。

已有最终内核时拒绝覆盖。只允许用户手动 fastboot boot，不 flash。
