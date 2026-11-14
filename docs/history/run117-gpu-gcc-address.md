# Run117：GCC 页基址修正与 memnoc 只读

更新：2026-10-31。

## Run116 的 panic 根因

```text
Kernel data abort, pc=0xfffffff00c0c9b2c, FAR=0xfffffff948756010
GPU A840 power fw=4/4
```

FAR 的页内偏移 `0x10` 与代码里的 GCC 偏移完全一致，所以崩溃点就是那次 GCC 读。
Run116 把 `gcc_gpu_gemnoc_gfx` 所在页手写成 `0x081000`，正确值是
`0x100000 + 0x71000 = 0x171000`；`0x81000` 没有设备后备，读第一拍就 data abort。
这是实现错误，不是硬件问题：GDSC 与 GPUCC 分支在前面已经成功。

同时确认 panic 渲染链路仍然完整：标题、caller、`fb=`、`FORMAT`、寄存器转储、`FAR/ESR`、
`HALTED`、`boot:` 追踪都在。第三行的 `GPU A840 power fw=4/4` 只是 `gpu_phase` 还没更新。

## 修正

1. 页基址与页内偏移由 DTB 常量推导，并用 `static_assert` 与宿主断言双重固定
   （`0x171010` / `0x171000` / `0x10`）。
2. GCC 分支本版只读：`gm=` 显示原值，不写。原因是 canoe 的 GCC 头文件尚未取得，
   `gcc_gpu_gemnoc_gfx` 身份只能由 DTB 的 `memnoc_clk = <&gcc 34>` 反推；
   先确认数值合理，下一版再写使能。
3. 三个轮询分支（`CX_GMU`/`CXO`/`HUB_CX_INT`）现在必须全部成功；
   AHB 依 `BRANCH_HALT_DELAY` 语义只写使能 + 延时，不判 halt。
4. 崩溃前先发布 `gpu_phase="powered"`，以后若后续步骤崩，HUD 第三行能区分
   “上电成功但后面崩”与“上电失败”。

## 下一步

- `g=1 m=1 x=1 h=1`、`gm` 合理 → 写 GCC memnoc 使能，然后进入 GMU TCM 加载。
- `n=2`/`n=4` → memnoc 地址不对，改从厂商 KGSL 的 `clock-names` 绑定或
  `vendor/qcom/opensource/graphics-kernel` 的 gcc 描述里取，不再猜。
- `a=` bit31 仍为 1 → AHB 真停，先解决 `hub_clk_src` 再谈 TCM。
- 仍未实现：RPMh、GPU 专用 SMMU、ZAP/secure。

## 镜像

```text
artifacts/current/run117/UniXNU-fairlady-run117-gpu-gcc-read-boot.img
90,488,832 bytes
SHA256 7d666af5be19de617a793b207ef88f5f362be22424aa7b086a097f33e7f5786a
```

## 实机确认（2026-10-31 22:53）

照片：`/home/osilvfe/Downloads/2026-10-31-22-53-57-789.jpg`
（`patches/run117/hardware-20261031-2253.json`，含 sha256）。

```text
RUN117 RAM=4096/4096M DATA=4/0 init=208 W=OFF GPU A840 powered fw=4/4
GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202
```

- `gm=0x88000003`：bit0 使能、bit1 hwcg、bit3/27/31 置位，说明 GCC memnoc 是真实 CC 寄存器
  且 bootloader 已经打开它，本版只读策略正确；
- `a=0x08000000`：bit31 为 0，AHB 分支在跑，未被 gateway 停掉；
- `cx=0xfa22f800`、`hw=0x82000202`：CX GDSC 保持上电，与 Run115 一致；
- 没有 panic：GCC 页基址 `0x171000 + 0x10` 的推导正确。

`hardware_tested=true`。Run118 直接以这份结果作为 TCM 访问的前置条件。
