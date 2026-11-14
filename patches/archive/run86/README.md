# Run 86：lsd 只读采集版

详细字段、限制、镜像及测试见 `docs/run86-lsd-diagnostic.md`。

- `XNU_FAIRLADY_LSD_TRACE` 默认关闭，本轮仅 syscall/console/probe 显式开启。
- 独立源码 patch 在原 BSD 返回处理后观察 lsd 的有限路径 syscall，不改返回或服务行为。
- 512 次路径采集预算、192 字节路径上限、退出首错保留；LS/CM/SB 等待栈四页及候选 worker 轮换。
- 固定十四行 HUD，仅变化行重画；保留正确 UEFI、原显示对象和旧镜像。

```sh
python scripts/test-fairlady-lsd-probe.py
python patches/run86/build-source.py
python patches/run86/build-image.py
python patches/run86/verify-container.py
python patches/run86/verify-services.py
python patches/run86/verify-abi.py
```

Observer 主机单测：

```sh
clang -std=gnu17 -g -fsanitize=address,undefined \
  -I out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver \
  drivers/BootProgress/Test/lsd-syscall.c -o out/run86-analysis/test-lsd-syscall
out/run86-analysis/test-lsd-syscall
```

十四行 HUD 单测使用 `-DXNU_FAIRLADY_UI_ROLE_PROBE=1 -DXNU_FAIRLADY_LSD_TRACE=1`
编译 `drivers/BootProgress/Test/scanout-hud.c`。
构建器保留已有内核，已存在最终内核时拒绝覆盖。只允许用户手动临时 boot，不 flash。
