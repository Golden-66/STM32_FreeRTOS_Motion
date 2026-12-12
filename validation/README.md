# 本机验证记录

- Windows 本机，Zig 0.15.2 / FreeRTOS Kernel V11.1.0。常规版与原始数据采集版均完成 Cortex-M4F 交叉编译。
- ARM ELF 已检查入口、Flash 起点、RAM 边界和 6 个向量绑定。常规版 BIN 为 10,828 字节，采集版为 10,900 字节。两版静态 RAM 均为 12,592 字节，含配置的 12 KB FreeRTOS heap。此数值不代表上板后测得的栈峰值。
- 核对 240 个合成验证窗口的全部定点分类分数与标签。Python 和本机 C++ 的输出逐项一致。浮点模型与定点模型在这个合成集合中均为 239/240。具体混淆矩阵见 [synthetic-metrics.json](synthetic-metrics.json)。
- 已检查 13 点推理节拍、序号间隙重置、无符号序号回绕、串口 CSV 不跨间隙窗口，以及固定环境下由训练脚本重生成同一权重。
- 尚无硬件测试记录。I²C 事务、DRDY 与 DMA 时序、动作准确率和端侧延迟仍需在 NUCLEO-F401RE 与 LSM6DSL 上验证。
