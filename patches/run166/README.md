# Run166

修复本板DT的`qcom,use-3-lvl-tables`限制未纳入GPU页表几何的问题。
共用派生函数改为`min(IDR2.UBS,39)`，同时用于普通GPU与secure CSW；GMU仍32位。
保留所有GPU地址、权限、SID/CB、TSB、固件、HWSCHED、签名PAS、CPU显示/触控/panic及六行HUD。
这是按原厂板级约束修源码，不是已确认900e唯一根因，也不是GPU渲染版本。

使用Run165冻结基线，重编GmuMemory/GpuSecureMemory/BootProgress三个对象并完整重链接。
顺序：`test.py`、`build.py`、`verify.py`、文档/catalog更新、`snapshot.py`。
新几何与21组实际安全后端、冻结START/CP/ZAP回归、真实重链和正确Run36拆包通过；尚未实测。
旧产物不覆盖，说明见[Run166](../../docs/history/run166-three-level.md)。
