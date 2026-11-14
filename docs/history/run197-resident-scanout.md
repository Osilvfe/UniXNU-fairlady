# Run197：整帧驻留、导入缓存与单次GPU提交

2026-11-08。Run196实机照片确认n127/v127、s9/0/h0，已越过64帧限制；w0仍不能证明HFI线上回绕。worker本次318ms、峰值641ms，单这个串行阶段约3.1fps上限，且不是纯GPU时间或完整UI帧率。证据为追加的run196/hardware-20261108-1547.json；原Run196编译源、boot和归档不变。

## 改造而非删除安全检查

Run196每帧11个256行band，各自创建/映射源和GOP，提交、等idle/fence、验收、撤映射并释放：共44次映射变更、88次context TLB同步。本轮保留已有GPU上下文/32MiB aperture、HWSCHED/固件/安全与公开FGPU资源上限，在可信显示路径内另实现整帧驻留。

- 源/GOP各预留16MiB IOVA跨度，物理数据最多4094页，另有私有只读源guard和独立GPU可写fence页；占用两个原8MiB槽，分配器禁止其他槽重叠。公开用户资源仍≤1025页/约4MiB，不放大用户PM4权限。
- GOP映射跨帧保留；最近一个系统descriptor的只读map、标准kernel任务pin、PA列表及GPU映射保留。源相同且长度/几何一致时复用；源变化先在已完成/空闲状态撤旧映射、释放旧pin，再导入新源。只缓存一个源，不无限积累系统帧。
- 保留逐页真实缓存属性校验和每帧发布，WCOMB/NC只做正确屏障，缓存型源仍维护真实映射；缓存不等于跳过CPU→GPU可见性。
- 正常同源帧零页表变更／零TLB刷新；换源只一撤一映射，即2次变更/4次context同步。首次建立源和GOP为2次映射/4次同步。实际每次图变更仍完整审计、TBU停/恢复及双context TLB同步，连续且等价的audit ranges合并，但不跳过PTE验证。稳定图不反复停TBU/改页表。
- 全帧11份已验证53词COPY主体连续存为583词IB，放在原已验证16KiB ring分配内的第二页。15词HFI RAW只引用这一个IB，整帧一次ACK/idle/私有设备fence，命令正文/零尾部在提交前后核对。几何与固定IOVA一致则复用不可变正文，不逐band上传/清零/销毁。
- 设备fence每帧先确认上次完成值与全部私有guard，再安全清零、使用新的非零32位stamp。源/GOP引用保持至整帧fence确认；失ACK、未返回IB、idle失败、fence或命令损坏均保留命令/引用/源pin/原swap，不重试未知DMA，不冒险CPU覆盖。
- 接管显示后拒绝迟到的探针session变更驻留资源。原签名/权限/自检路径不扩权。原swap仅在整帧GPU完成并像素验收后退休；没有提前退休或新异步多帧队列。

前两帧仍全像素对照，此后每band首/中/末行抽验，实际像素检查不由命令计数代替。最初峰值会包含首次导入和全像素检查，应观察后续帧耗时，而不是将启动峰值误作稳态帧率。

## 测试与边界

ASan/UBSan运行真实生产VM/完整Frame API/PM4解释器：三band/实际pitch/源非连续PA、GOP连续PA、五帧仅一次命令发布、复用零VM变更、HFI回绕与32位fence跨65535、私有guard、越界拒绝、ACK/fence/IB不返回和命令损坏保留。另完整映射两个最大16MiB跨度、8192个PTE和源RO位，验证旧槽不重叠；不将主机模拟当作GPU性能证明。

真实worker源码另测21种模式，包括257次连续缓存命中、换源重建、1216×2640/11band全尺寸帧、WCOMB、64字节bias、错误属性/短物理段/像素缺失、Busy/撤映射/complete失败与原panic有界等待。原用户探针、资源/合成、显示/原panic、UFS30秒绝对期限等回归保持。

本轮仍是整帧GPU扫描复制，不是Metal/Turnip系统图层渲染，尚未实现多帧异步流水、硬件vsync/帧节奏或证明60fps。下一步按实际分项时间选择瓶颈，不凭型号承诺帧率。

## 产物与观察

只换boot：artifacts/current/run197/UniXNU-fairlady-run197-gpu-scanout-boot.img。根盘和用户态不换、不刷分区；Run36 shim/正确UEFI/DTB/签名/FAT封装、ADT、4GiB/1GiB RAM Data、init208、触控、原panic和≤6行/80列HUD保持，物理写入OFF。

90,697,728字节；SHA256 `0a5b85ca7438becabf6a142a95366692c2d0cfef3f4af13f7bba78dc470fdb32`。10个实际ARM64对象源码重编译/重链、真实Frame API/VM与21类worker ASan/UBSan、Run36独立拆包/原ADT配置/原显示成员、冻结与复用输入及47组MMIO store/barrier审计均通过；手机性能待测。

健康行：GPUD n=<完整验收帧> ms=<本帧>/<峰值> t=<导入>/<GPU>/<像素验收> r=<源缓存命中0或1> w=<HFI回绕> h=0。所有时间单位毫秒；GPU项仍包含命令核对、ACK/idle/fence及guard，不是纯GPU timestamp。r0不一定是失败，系统轮换descriptor会自然换源；GOP和帧命令仍可复用。原失败行继续显示s/d/a/h。

请在n持续增长后拍一张完整HUD，保留ms/t/r/h；首两帧较慢属重验证成本。画面静止没有新offer时n不变不直接代表阻塞。若失败或h1保留完整故障行，无需重跑旧900e版本或采集加密dump。

## 后续实机证据（原发布物不改）

16:25照片`n174 ms23/348 t13/5/4 r0 w0 h0`，copy174/0、retire173：单次整帧持续扫描输出与完成链通过，本次worker23ms，最近源缓存未命中。13ms主要是导入阶段，但无法仅凭照片区分轮换descriptor与新包装器，不把23ms倒数当作实测UI帧率。追加证据`patches/run197/hardware-20261108-1625.json`及照片，原编译源/boot/冻结归档不改。后续[Run198](run198-surface-cache.md)按最新上游思路做多源保留和严格backing复用。
