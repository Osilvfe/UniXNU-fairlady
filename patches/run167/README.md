# Run167

按固定SM8850原厂HWSCHED合同，将普通GPU全局资源迁入TTBR1全局窗口。
GPU/HFI地址采用原厂49位形式，建表/ECATS显式符号扩展；TTBR0使用独立真实空根，不保留旧低地址别名。
GMU仍32位、secure仍原SID2/CSW/TSB与真实CP_PIXEL权限；CP/ZAP对象和固件不改。
GPU池虚拟偏移不再由物理arena偏移决定，附带保持4KiB到2MiB的对齐。
原厂HFI的align字段约束GMU VA/映射大小，不应误称GPU64KiB对齐缺陷或900e已确认根因。

只重编GmuMemory和BootProgress，完整重链，保持正确Run36链、根盘、CPU显示/触控/panic及六行HUD。
顺序：test.py、build.py、verify.py、文档/catalog、snapshot.py；不覆盖Run166。
这是有原厂依据的布局修正候选，不是900e已解决或GPU渲染已通过的声明。
