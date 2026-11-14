# Run202：库文件资格与 dyld 首因

Run201的19:15照片确认Turnip的dlopen失败、M6501／E6501、q0/0，尚未进入Vulkan。上版95字节错误捕获先保留了长路径，真正原因被丢弃；这是报告格式问题，不能将其解读为已经证实缺文件／符号／签名。Run201原镜像、源和归档不改。

## 新版本

- dyld错误先定位第一个tried路径的括号内原因，保留内部嵌套括号，只取该次原因，避免备用路径的no-such-file掩盖首因。无tried时保留symbol／Library／signature等原错误。
- dlopen之前NOFOLLOW打开实际库、验证regular-file／当前root所有权／0755、精确长度、ARM64普通子类型／Mach-O dylib头，再分块读取并核对完整已签名文件SHA256。期望值在签名库生成之后写入探针输入，不是对任意文件临时自签或忽略错误。
- 库预检失败显示`LIB open e=…`、size、identity、format或hash mismatch；此时GPUE附`A=文件数/写入/已相同/失败/最后errno`，直接读取原安装器计数。库验证通过后才执行真正的dlopen和原nmb测试；不绕过签名、Vulkan能力或驱动方法检查。
- GPUE仍替代GMUM一行，GPUR仍保留M／E／b／op／q，六行80列不变。真正错误先于长路径，避免为了读到原因再密集拍摄。

## 产物与验证

只换boot：`artifacts/current/run202/UniXNU-fairlady-run202-turnip-metal-boot.img`。100,225,024字节，SHA256 `9bbc640551ec8e3e1c8c6bc79d5b6c8e0973d7f74e6799913958b9f6c8763206`。预链接128,094,208字节，UEFI 128MiB限制下仍余6,123,520字节。原21H461根盘、4GiB／1GiB RAM Data、init208、正确Run36 UEFI／shim／DTB／签名、触控、panic和物理写入OFF保持。

11对象实际ARM64重编译／重链、原GPU／Surface／28类worker／Native范围／原签名表密码学回归、生产错误解析／格式化和库预检ASan/UBSan通过。库预检主机以相同生产C源码、OpenSSL哈希后端测试已签名真实库及缺失、短文件、损坏、mode、symlink、错误CPU；目标用CommonCrypto。主机不执行iOS dyld或GPU shader，不能据此认定修复device创建。

原压缩表／NativeUfs档案逐字复用、Run36封装／配置／信任／4KiB签名页、MMIO及只读压缩数据链接审计保持。原第三方库／A840v2 profile不重编译或替换。仍未确认库为何不能加载，不凭猜测去改GPU供电／SMMU、安装器事务或安全开关。

## 拍摄

只需失败后的**完整GPUE＋GPUR**。若LIB错误，保留A五项及e；若dyld错误，GPUE应直接出现实际原因而不是`dlopen(/private/…): tried:…`长前缀。通过加载后继续按实际Metal阶段推进；最终仍要求M650f／E0／b0／q=N/N且N>0，尚未取得实机Metal资格。
