# Run201：Vulkan device 失败信息闭环

19:15实测补充：已出现GPUE，确认`dlopen(/private/var/ngpu/libvulkan_freedreno.dylib,0x0006)`失败，M6501／E6501、q0/0；尚未进入Vulkan初始化。长路径占满错误摘要，真正的首个尝试失败原因在截断之后，不能据此认定缺文件或缺符号。下一轮应提取首个`tried`路径括号内原因，并核实实际库文件／安装结果，而不是再改GPU供电或SMMU。

## Run200实测

18:51正确照片为RUN200、gpu-user-ready、firmware4/4、init208、`GPUR M=6501 E=6501 b=0 op=18/0 q=0/0 r=0`。GMU准备已通过，Metal runtime在device创建阶段失败，尚无GPU提交。op18/0只是结束Note成功；无法仅凭它认定Turnip已枚举或VkDevice已创建。先前RUN120／memfail照片由用户撤回，不记为Run200回归。证据`patches/run200/hardware-20261108-1851.json`追加，Run200原发布物和冻结源码不改。

## 本轮处理

真正nmb_selftest之前以RTLD_NOW打开同一已签名Turnip库并检查vkGetInstanceProcAddr，捕获真实动态装载／缺符号错误；正常装载后继续原真实Metal计算／渲染／host import／IOSurface测试。失败将规范化后的最多95字节错误保存到RAM Data固定96字节文件。原测试库、A840v2 profile和用户态版本不变，不猜测修改电源／SMMU，也不使用假设备绕过Vulkan能力检查。

内核仅在6500段失败结果出现后读取报告，通过原同卷、root、0600、精确长度、NOFOLLOW以及ASCII／NUL检查，关闭成功后一次性发布。错误读取不依赖Native连接，能覆盖device打开失败；GPUE用原GMUM一行固定显示前74字节，GPUR保留原状态及q，仍≤六行／80列，无持续日志绘制开销。不重新引入panic画布。

支线修复Native CP_REG_TO_MEM验证：旧实现统一检查4096字节，对短回写过度拒绝，对4095 dword回写反而不足。新实现按CNT（0按1）、64位读成对上取整、精确目标字节数和完整寄存器范围校验；仅额外允许已有NativeTimestamp使用的0x8e7–0x8e8计数器只读范围，不开放低寄存器写入。最大非64位回写16380字节，64位成对为16384字节；不是64字节上取整。保持只读BO拒绝、嵌套IB快照、私有fence和未知DMA隔离。

## 发布与测试

`artifacts/current/run201/UniXNU-fairlady-run201-turnip-metal-boot.img`，100,225,024字节，SHA256 `fd69d31557adae9a82027d1ac12b454fc4338f8a425713a62994efadaaabd472`。只换boot，Run36 UEFI／shim／DTB／签名、21H461根盘、4GiB CPU RAM／1GiB RAM Data、init208、触控、原panic和物理写入OFF不变。预链接128,094,208字节，128MiB限制下余量6,123,520字节，保留Run200压缩成果。

11对象实际ARM64重编译／重链、原GPU／Surface／28种worker、原签名表还原／RSA／SHA256认证、Native寄存器精确范围／RO／越界与生产错误读取／格式化ASan/UBSan、Run36封装／配置／信任／签名、MMIO及只读压缩表链接审计通过。NativeUfs和原签名策略档案直接复用Run200原字节；真正Turnip库／Rust runtime不重编译，仍为固定输入。主机不执行苹果框架或GPU shader。

下一张照片保留**GPUE＋GPUR**。若仍6501，GPUE才是区分dyld／缺符号、cache、Vulkan枚举、能力检查、逻辑device创建的依据；若越过6501则继续按实际失败阶段推进。成功仍须M650f／E0／b0／q=N/N且N>0，不将op18成功或GPU扫描输出当作Metal成功。实机渲染待测。
