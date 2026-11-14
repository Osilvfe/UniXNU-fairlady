# Run117：修正 GCC 页基址，memnoc 先只读

Run116 实机 panic（`patches/run116/hardware-20261031-2245.json`）是**我自己算错地址**：

```text
Kernel data abort, pc=0xfffffff00c0c9b2c, FAR=0xfffffff948756010
GPU A840 power fw=4/4
```

- FAR 末位正是 GCC 的页内偏移 `0x10`，说明崩溃点就是那次 GCC 读；
- 我把 `gcc_gpu_gemnoc_gfx` 的页基址手写成了 `0x081000`，正确值是
  `0x100000 + 0x71000 = 0x171000`。`0x81000` 没有设备后备，首次访问即 data abort；
- 顺带确认：Run113 的 panic 渲染仍然完整（caller、`fb=`、FORMAT、寄存器、FAR/ESR、`HALTED` 都在），
  只是 `gpu_phase` 还停在 `power`，所以第三行是 `GPU A840 power fw=4/4`。

## 本轮改动

1. **地址改为从 DTB 常量推导**，不再手写页号：

```cpp
kGccBase   = 0x0100000;   // DTB clock-controller@100000
kGccBytes  = 0x1f4200;    // DTB reg size
kGccMemnoc = 0x071010;    // gcc_gpu_gemnoc_gfx
kGccPage   = (kGccBase + kGccMemnoc) & ~0xfff;   // 0x171000
kGccOffset = (kGccBase + kGccMemnoc) & 0xfff;    // 0x10
```

   并有 `static_assert` 校验寄存器落在 DTB 窗口内、页/偏移拆分正确；宿主测试再断言
   `0x171010`、`0x171000`、`0x10` 三个值，防止同类算术错误回归。

2. **GCC 分支本版只读**：读 `0x171010` 原值写进 HUD（`gm=`），不写。
   理由：我们还没在屏幕上确认该寄存器就是 `gcc_gpu_gemnoc_gfx`（canoe 的 GCC 头文件拿不到，
   只能由 DTB 的 `memnoc_clk = <&gcc 34>` 反推）。先看到值，再决定是否使能。
   `gccState`：`0` 只读已采样、`1` 已在运行、`2` 读到 0（不是 CC 寄存器）、`3` 使能未锁存、`4` 窗口未映射。

3. **失败语义收紧**：`CX_GMU/CXO/HUB_CX_INT` 三个必须全部成功，否则
   `result=Timeout` 并给出 `f=10/11/12`；AHB 仍按 `BRANCH_HALT_DELAY`（写使能 + 10 µs），
   只记录原始回读值 `a=`，不参与失败判定。

4. HUD 第五行：

```text
GPUP g=1 m=1 x=1 h=1 n=0 gm=80000000 a=8000000 cx=fa22f800 hw=82000202
GPUP FAIL r=... f=... g=.. m=.. x=.. h=.. n=.. gm=.. a=.. cx=.. hw=..
```

   - `g` CX 域、`m` CX_GMU、`x` CXO、`h` HUB_CX_INT；
   - `a` AHB 原始回读（bit31=1 才是真的停着）；
   - `cx` GDSCR、`hw` GDS_HW_CTRL；
   - `n/gm` 是 GCC memnoc 状态与原值。

## 构建与验收

```sh
python patches/run117/build.py
python patches/run117/test.py
python patches/run117/hardware-audit.py
python patches/run117/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run117/build/fairlady/kernel/kernel.macho --report out/current/run117/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run117/prelink/kernel.prelinked.macho --report out/current/run117/analysis/early-prelink-alignment.json
python patches/run117/verify.py
python patches/run117/snapshot.py
```

宿主模型 9 种情形：只读路径（5 次写、`n=1`）、只读且分支停止（`n=0`）、可写使能成功、
GCC 读到 0（`n=2`）、使能不锁存（`n=3`）、已上电零写、AHB 无 halt 位、GDSC 超时回滚、
HUB 超时 `f=12`、GCC 未映射 `n=4`、GPUCC 未接线零写。

## 镜像

```text
artifacts/current/run117/UniXNU-fairlady-run117-gpu-gcc-read-boot.img
90,488,832 bytes
SHA256 7d666af5be19de617a793b207ef88f5f362be22424aa7b086a097f33e7f5786a
```

## 判读

- `g=1 m=1 x=1 h=1`：CX 域与三个轮询分支全部确认，AHB 见 `a=`；
- `n=1` 或 `n=0` 且 `gm` 是合理的 CC 值（`0x80000000`/`0x08000000` 一类）→ 下一版可以放心写使能；
- `n=2`（读回 0）或 `n=4` → 该窗口/地址不是 GCC 的 memnoc 分支，需要换来源确认；
- `a=` 的 bit31 若仍为 1 → AHB 真停，得先查 `hub_clk_src`；
- 若再次 panic，`gpu_phase` 现在是 `powered`，第三行会显示 `GPU A840 powered fw=4/4`，
  便于区分“上电成功但后续步骤崩”与“上电本身失败”。
