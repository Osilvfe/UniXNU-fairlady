# Run 87：seeding 活动采集源码版

详见 `docs/run87-seeding-activity.md`。新默认关闭开关
`XNU_FAIRLADY_LSD_ACTIVITY` 在本轮 console/probe 显式启用。
新增实际 lsd syscall 调用线程栈、有限分时路径采样和 LS/IN 服务快照。
十四行显示预算不变，没有修改服务行为或对内核二进制打指令补丁。

```sh
python scripts/test-fairlady-lsd-activity-probe.py
python patches/run87/build-source.py
python patches/run87/build-image.py
python patches/run87/verify-container.py
python patches/run87/verify-services.py
python patches/run87/verify-abi.py
```

实际 observer 主机单测：

```sh
clang -std=gnu17 -g -fsanitize=address,undefined \
  -I out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver \
  drivers/BootProgress/Test/lsd-activity.c -o out/run87-analysis/test-lsd-activity
out/run87-analysis/test-lsd-activity
```

活动 HUD 单测对 `drivers/BootProgress/Test/scanout-hud.c` 使用
`-DXNU_FAIRLADY_UI_ROLE_PROBE=1 -DXNU_FAIRLADY_LSD_TRACE=1 -DXNU_FAIRLADY_LSD_ACTIVITY=1`。
完整测试日志已保存在 `out/run87-analysis/`。

构建器包装 Run 85 构建入口，替换为 Run 87 输出及 Run 86 输入路径；复用 Run 86
`systemcalls.o` 和源码 hook。源码文件哈希见 `source-build.json`，复用输入见
`reused-link-inputs.json`。已有最终内核时构建器拒绝覆盖；保留历史产物。
源码快照在 `out/run87-analysis/source-snapshot.tar.gz`；仍需要已有构建现场及工具链。
仅用户手动 fastboot boot，不 flash。
