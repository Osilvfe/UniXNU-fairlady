# Run209：原生 IB 层级与运行期提交闭环

Run208实机没有显示CHK，首个ABI错误为op5/e00002ca（kIOReturnIOError），q0/0。此前把cache、RAW传输和idle合成一个错误，不能据此断言已经执行shader。

源码审计发现额外封装层：RAW→私有根IB→Turnip原始顶层IB，使原本应在IB1的Turnip移到IB2，嵌套命令可成为IB3；固定Mesa明确指出concurrent-binning逻辑在IB2会挂起。Run209将同批已校验/重定位的顶层命令按顺序复制到单个私有根流，RAW只进入一次IB1；子IB仍保持IB2。不flatten子IB、DrawState、amble，不删除用户包，也不扩权。实际Run208错误是否由此触发仍待手机确认。

同时补齐上游ring入口的CACHE_FLUSH7/CACHE_INVALIDATE7/WFI，再启用BOTH线程；保留fence前双线程DrawState/amble清理。seal逐词比对私有原快照与拼合根流、精确首尾及所有边界；根流额外空间计入原1MiB预算，不够则发送前拒绝。普通IB最多两层，其他图递归仍有八层上限。原19词RAW与32词上限不改。

原第五行在失败时显示GPUE RUN s/tx/ack/idle/f/x，不增加屏幕行：
- s1入口健康/频率，s2封套，s3RAW传输，s4idle，s5私有fence。
- s7/s8分别是BO前/后cache检查失败，另显示bo。
- tx是传输返回码（十六进制）；100..104是发送前门控，0表示传输成功。ack是HFI状态，idle为原等待原因，f为实读/预期fence，x为SMMU/异步故障种类。
- CHK仍优先显示整批最多五个拒绝头。GPUR保留原M/E/b/op/q/cm/kg，不用初始M36冒充最终M650f。

回归执行实际生产submit/execute与固定Turnip起步片段。受限主机解码模型按真实RAW/IB图读取私有fence包，不再直接写成功stamp；复现旧封装第三层失败，检查新布局IB1/IB2、同批顺序、128buffer、原buffer覆写、budget、cache前后失败、超时/poison与引用保留。模型不模拟GPU shader、HFI固件或完整PM4语义，不能当实机验收。

构建python patches/run209/build.py，随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run209/UniXNU-fairlady-run209-turnip-metal-boot.img。失败拍完整GPUE和GPUR；完整离屏通过仍需M650f/E0/b0/q=N/N、N>0以及实际像素检查。

真实Turnip/probe/签名/trust/addon逐字复用Run208；Run36 UEFI/封装/128MiB上限、4GiB/1GiB RAM Data/init208、UFS期限与无重试、触控/原panic/六行HUD/物理写入OFF保持。原发布物不变。详见docs/history/run209-native-ib-runtime.md。
