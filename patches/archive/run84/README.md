# Run 84：scanout 三行定位 HUD

详细依据、局限和镜像见 `docs/run84-scanout-hud.md`。

- 设备 adapter 记录已有 source sample，并在成功 copy 观察后通知控制台完成。
- `XNU_FAIRLADY_SCANOUT_HUD` 默认关闭，本轮明确开启；独立 gate、三行有界写入、失败/panic 接管。
- 不改变原 GOP 后端、填黑、IOSurface、返回值、swap retirement 或七个时间戳映射。
- `build-source.py`、`build-image.py`：重编 adapter/bridge/控制台，完整链接和原固件打包。
- `test-observer.py`、`drivers/BootProgress/Test/scanout-hud.c`：实际回调和 renderer 执行。
- `verify-abi.py`、`verify-container.py`、`verify-services.py`：原 ABI、固件、策略、archive/源文件核对。

HUD 单测：

```sh
clang -std=gnu17 -g -fsanitize=address,undefined \
  -I out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver \
  drivers/BootProgress/Test/scanout-hud.c -o out/run84-analysis/test-scanout-hud
out/run84-analysis/test-scanout-hud
```

这是定位版，不是黑屏根因或 UI 成功结论。保留旧轮，只允许用户手动临时 boot。
