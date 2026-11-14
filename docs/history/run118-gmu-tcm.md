# Run118：GMU 固件写入 ITCM/DTCM

2026-11-02 实机确认：`it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001`。
证据：`patches/run118/hardware-20261102-2206.json`。此处仅提升 TCM 写入/回读这一里程碑；
启动约 17 秒的照片不能代表后期首帧或持续触控结果。后续见 Run119 的 DDR/ATOS 测试。

更新：2026-10-31。

## 前置：Run117 实机全绿

```text
GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202
```

`patches/run117/hardware-20261031-2253.json`。CX 域上电、三个轮询分支使能、
AHB 未停、GCC memnoc 由 bootloader 打开（bit0=1），因此 Run118 不需要再动时钟，
可以直接访问 GMU 寄存器窗口。

## 镜像格式（21H461 `gen80200_gmu.bin`，114231 字节）

厂商 `gen8_gmu_load_fw()` 把镜像当作扁平的
`{addr,size,type,value}` 记录流，每条记录后跟 `size` 字节载荷：

| # | addr | size | 含义 | 本轮去向 |
|---|---|---|---|---|
| 0–4 | 0 | 0 | core/core_dev/pwr/pwr_dev/hfi 版本记录 | 读取 core，其余跳过 |
| 5 | 0 | 1 | 能力字节 | ITCM，`1>>2=0` 字 |
| 6 | 0 | 2 | 能力字节 | ITCM，0 字 |
| 7–15 | — | 0 | PREALLOC / PERSIST 请求 | 跳过 |
| 16 | 0 | 508 | CM3 代码 | ITCM 127 字 @ `0x1b400` |
| 17 | `0x4000` | 113288 | GMU cache（DDR VMA） | 跳过，需要 GMU 页表 |
| 18 | `0x10007f98` | 40 | DTCM 数据 | DTCM 10 字 @ `0x1d3e6` |
| 19 | `0x10007fdc` | 24 | DTCM 版本块 | DTCM 6 字，core 在 `0x1d3f8` |

字偏移公式与厂商一致：`tcm_start + (addr - vma_start)/4`，
写 `size>>2` 个字；非整字大小的能力记录因此写 0 字，而不是报错。

`0x10007fdc` 块内容：`ffffffff 50030030 ffffffff 50000124 00000000 20070001`。
偏移 `0xff8`（core）= `0x50030030`、`0xff9`（core_dev）= `0xffffffff`、
`0xffa`（pwr）= `0x50000124`、`0xffb`（pwr_dev）= `0`、`0xffc`（hfi）= `0x20070001`，
与厂商 `gen8_gmu_version_info()` 的读法完全对齐。

## 本轮改动

1. `GmuLoadSeq.h`：可移植的块解析 + TCM 写入 + 版本回读，模板化端口只提供
   `read(wordOffset)` / `write(wordOffset,value)`，内核与宿主共用同一份逻辑。
   所有 VMA 判定都先比较 `delta = addr - base` 再比较 `size <= span - delta`，
   避免地址落在 VMA 之后时无符号回绕导致越界写（宿主测试的第一版就踩了这个坑）。
2. `GmuLoad.cpp`：映射 `gmu@3d37000` 的 `0x68000` 窗口（DTB 同源），
   从 `fairlady_gpu_firmware[]` 里按名字找 `gen80200_gmu.bin`，不额外引入固件副本。

   这里有一个容易写错的基址换算：GMU 寄存器号是**字索引**，但 `gmu@3d37000`
   的映射并不是简单的 `offset*4`。上游的写法是
   `GMU_BYTE_OFFSET(gmu, reg) = (reg << 2) - mmio_offset`，
   `mmio_offset = gmu_start - kgsl_3d0_start = 0x3d37000 - 0x3d00000 = 0x37000`。
   所以 ITCM 字 `0x1b400` 在本映射内是字节 `0x36000`，而不是 `0x6d000`
   （后者会落到 `0x3da4000`，超出 DTB 的 gmu 区域）。代码用
   `kGmuMmioOffsetWords = 0xdc00` 做减法，并用 `static_assert` 固定
   ITCM 起点 `0x36000`、DTCM 末尾 `0x3e000` 都在 `0x68000` 窗口内；
   宿主测试第 10 组也断言这三个数。
3. `GpuStart.cpp`：上电成功后进入 `gpu_phase="gmu-load"`，成功后为 `gmu-tcm`，
   失败为 `gmu-fail`；新增第六行 HUD `GMUL`。
4. HUD 从 5 行扩到 6 行，仍然只占顶部；`GPUP` 行保留，便于同时判断供电与 TCM。

## 边界

- 不释放 CM3 复位（`GEN8_GMUCX_CM3_SYSRESET` 未写）；
- 不发任何 HFI、不调用 `gmu_device_start`、不配置 AO/RPMh；
- 不建立 GMU 页表，因此 `0x4000`/`0x60000000`/`0xc0000000` 三个 DDR VMA 的块
  只统计不写（`sk=`）；
- 不碰 GX 引擎寄存器、不建 GPU SMMU、不加载 AQE/SQE、不做 ZAP/secure。

## 构建

```sh
python patches/run118/build.py
python patches/run118/test.py
python patches/run118/hardware-audit.py
python patches/run118/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run118/build/fairlady/kernel/kernel.macho --report out/current/run118/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run118/prelink/kernel.prelinked.macho --report out/current/run118/analysis/early-prelink-alignment.json
python patches/run118/verify.py
python patches/run118/snapshot.py
```

## 镜像

```text
artifacts/current/run118/UniXNU-fairlady-run118-gmu-tcm-boot.img
90,488,832 bytes
SHA256 c80922208aa8271edb01ac93c31c7fac6a00e0f0d167930e52834b1bd4e639d0
```

## 判读与下一步

- `GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001`：
  TCM 写通且版本正确。下一步是 AO 配置、GMU 页表与 `gmu_device_start`（仍不到 HFI）。
- `m=1`：ITCM 写了但版本不符 → 复核 DTCM 段与 `0xff8` 地址；
- `m=0`：写入未落盘（复位/时钟/AHB），先看同屏 `cx=/hw=/a=`；
- `GMUL FAIL r=... b=... a=... s=...`：块解析/VMA 判定失败，`b` 是第几个载荷块，
  不会写坏 TCM 之外的寄存器。
