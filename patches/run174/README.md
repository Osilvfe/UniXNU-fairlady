# Run174：真实A2D离屏填充候选

Run173实测256次独立CP写回与整页验收通过。缩短重复自检至8次，随后用A8xx A2D引擎连续执行四轮R32_UINT离屏填充。
目标为既有且未交给AP ring的8KiB缓冲：首4KiB作为1024个像素，余下4KiB作保护区；既有memptrs页保存四个独立CACHE_CLEAN完成戳。
不新增映射，不改SMMU、电源、微码、签名或用户态；CPU不填充目标，也不写非零完成值。

参考13T的A830SelfTest::blitWords，但不照搬A830的12MiB/完整深度缓存布局。
固定Mesa dcc51bad2014f2ed48be75333cd9480f18e8e592：A840 gen2、6 CCU、3 slice，实机GMU上下文18MiB，
sysmem深度缓存192KiB/CCU（3/4）、颜色128KiB/CCU；计算depth=0xed0000、color=0xff0000、RB_CCU_CACHE_CNTL=0xced00ff0。
上下文不符则拒绝。寄存器/PM4合同与同版XML逐项核对，参考原字节随源码归档。

仅允许精确46词RAW流：BR线程同步、CCU清理/失效、固定R32_UINT目标、A2D BLIT、CCU清理、CACHE_CLEAN设备完成戳和线程恢复。
每轮严格检查1024像素、整页保护区、所有完成戳与原提交记录，颜色不同且复用前必须完成上一轮；在途故障隔离且不复位GMU。
本地用模拟固件验证实际提交/API/RAW/idle/隔离函数，覆盖缺失/旧像素、坏戳、保护区、ACK/idle/CM3与重入，不冒充硬件结果。
不再重复未改动安全/电源模块的整套历史回归；其Run173源码哈希与既有结果保留，生产对象仍重编和完整重链。

目标：GPU2D s=36/0 n=4/4 f=47320004 px=ff20c0e0 ok=1 p=0，alive继续增长。
本轮是离屏2D引擎测试，不在屏幕绘制色块，也没有接Turnip/Metal/IOSurface，不代表Hello或系统GPU加速。
正确Run36 UEFI、21H461根盘、4GiB/1GiB RAM Data、原CPU显示/触控/panic、六行HUD和物理写入OFF保持。
