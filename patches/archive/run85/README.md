# Run 85：UI 服务等待与交接后首错

实机依据、上游对照、像素预算与镜像见 `docs/run85-ui-waits.md`。

- 默认关闭 `XNU_FAIRLADY_UI_ROLE_PROBE`；本轮 probe 和 console 显式开启。
- SB/BB/RunningBoard 使用互不重叠的主线程/候选 worker 槽，五秒独立采样，不改用户态。
- 十二行 HUD 恢复已有退出与首错；空闲不重画相同文本，真实复制后重画。
- 原后端、adapter、ABI bridge 与 bindings 对象不变，不伪造帧或服务应答。

```sh
python scripts/test-fairlady-ui-probe.py
python scripts/test-fairlady-ui-roles.py
python patches/run85/build-source.py
python patches/run85/build-image.py
python patches/run85/verify-container.py
python patches/run85/verify-services.py
python patches/run85/verify-abi.py
```

实际 HUD 单测分别不带/带 `-DXNU_FAIRLADY_UI_ROLE_PROBE=1`：

```sh
clang -std=gnu17 -g -fsanitize=address,undefined \
  -DXNU_FAIRLADY_UI_ROLE_PROBE=1 \
  -I out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver \
  drivers/BootProgress/Test/scanout-hud.c -o out/run85-analysis/test-service-hud
out/run85-analysis/test-service-hud
```

构建器仅重编 console/probe 并完整重链接；保留上一轮输入，不覆盖已存在的内核。
这是定位版，尚未实机验证；仅用户手动临时 boot，不 flash。
