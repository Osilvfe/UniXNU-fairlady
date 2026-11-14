# Run118：把 GMU 固件写进 ITCM/DTCM

实机更新（2026-11-02）：`GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001`，
TCM 写入与回读已确认。证据见 `hardware-20261102-2206.json`，后续为 Run119。

Run117 的 HUD 已实机确认（`patches/run117/hardware-20261031-2253.json`）：

```text
GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202
```

`gm` bit0 已置位说明 `gcc_gpu_gemnoc_gfx` 由 bootloader 打开、无需再写；
`a` 的 bit31 为 0（AHB 分支在跑）、`hw` 的 bit31 为 1（CX GDSC 保持上电）。
GPUCC、CX 域、三个轮询分支、AHB 与 GCC memnoc 至此全部硬件确认。

## 本轮改动

1. **新增 `GmuLoadSeq.h`**：按厂商 `gen8_gmu_load_fw()` 的语义遍历
   `gen80200_gmu.bin` 的 `{addr,size,type,value}` 记录：
   - `size==0` 是版本/预分配记录，跳过；
   - ITCM（`0..0x4000`）写到 `GEN8_GMU_CM3_ITCM_START=0x1b400`，
     字偏移 `addr/4`；
   - DTCM（`0x10004000..0x10008000`）写到 `GEN8_GMU_CM3_DTCM_START=0x1c400`，
     字偏移 `(addr-0x10004000)/4`；
   - DDR VMA（GMU cache `0x4000`、noncached `0x60000000`、external `0xc0000000`）
     需要 GMU 页表，本轮只统计、不写；
   - 1/2 字节的能力记录按厂商 `size>>2` 只写整字，不拒绝。

   真实 21H461 镜像的块表（宿主测试逐条断言）：

   | 块 | addr | size | 去向 |
   |---|---|---|---|
   | 1 | `0x0` | 1 | ITCM，0 字 |
   | 2 | `0x0` | 2 | ITCM，0 字 |
   | 3 | `0x0` | 508 | ITCM，127 字（首字 `0x10007f80`） |
   | 4 | `0x4000` | 113288 | DDR，跳过 |
   | 5 | `0x10007f98` | 40 | DTCM，10 字 |
   | 6 | `0x10007fdc` | 24 | DTCM，6 字（含版本块） |

2. **基址换算**：GMU 寄存器号是字索引，`gmu@3d37000` 映射的字节地址要减去
   `mmio_offset = 0x3d37000 - 0x3d00000 = 0x37000`（上游
   `GMU_BYTE_OFFSET = (reg<<2) - mmio_offset`），即 `kGmuMmioOffsetWords = 0xdc00`。
   ITCM 起点因此是窗口内 `0x36000`、DTCM 末尾 `0x3e000`，都在 DTB 的 `0x68000`
   范围内；`static_assert` 与宿主测试同时固定这三个数。

3. **版本回读**：写完后读 `DTCM+0xff8..0xffc`，即厂商
   `gen8_gmu_version_info()` 的 core/core_dev/pwr/pwr_dev/hfi。
   真实镜像在 `0xff8` 放 `0x50030030`，所以回读值既是版本证据，也是
   “TCM 写路径真的生效”的证据。HUD 的 `m` 位：bit0 ITCM 首字回读一致，
   bit1 core 与镜像自述版本一致。

4. **只做 TCM**：不释放 CM3 复位、不发 HFI、不调用 `gmu_device_start`、
   不碰 GX 引擎寄存器、不建 SMMU 页表。

5. HUD 增加到 6 行（仍是顶部紧凑 HUD，不超屏）：

```text
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
GMUL FAIL r=... b=... a=... s=... it=... dt=... v=...
```

   `it/dt` = 实际写入的 ITCM/DTCM 字数，`sk` = 跳过的 DDR 块数，
   `m` = 回读匹配位，`v/p/h` = core/pwr/hfi 版本。

## 构建与验收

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

宿主模型 9 组：真实镜像（6 个载荷块、143 字写入、DTCM 版本回读）、
截断载荷、非整字长度、越界 VMA、DTCM 跨界、纯版本镜像、DDR 跳过、
空镜像、写入不锁存（`m=0`）。

## 判读

- `GMUL it=127 dt=16 sk=1 m=3 v=50030030 ...`：TCM 写通、版本正确，
  下一轮可以做 `gmu_device_start` 前的 AO 配置与 DDR 页表。
- `m=1`：ITCM 写了但版本不对，说明 DTCM 段或版本地址需要复核。
- `m=0`：写入没有落到 TCM（CM3 复位/时钟/AHB 之一未就绪），
  先查 `cx=`/`hw=`/`a=` 与 `GMUL FAIL` 的 `b/a/s`。
- `GMUL FAIL r=... b=...`：块解析或 VMA 判定失败，`b` 是第几个载荷块，
  `a/s` 是它的 addr/size；不会写坏其它寄存器。
