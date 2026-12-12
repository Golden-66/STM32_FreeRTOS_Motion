# STM32 + FreeRTOS 端侧动作识别

使用 NUCLEO-F401RE 与 LSM6DSL 六轴 IMU，在 Cortex-M4 上运行 INT8 一维卷积模型。演示分类包括静止、向左滑动、向右滑动和摇晃，分数间隔过小的窗口输出 unknown。推理在 MCU 上执行。

## 数据链路

1. LSM6DSL 配置为 104 Hz，陀螺仪数据就绪信号接入 EXTI。中断仅通知高优先级采集任务。
2. 采集任务使用 I²C1 DMA 连读 12 字节，DMA 完成中断唤醒任务。采样通过固定深度的 FreeRTOS 队列传给推理任务。接收错误会重置 I²C 并重新探测传感器。
3. 推理任务维护 52 点窗口，以 13 点为步长。溢出、超时或样本序号跳变时丢弃跨间隙的窗口。加速度三轴按窗口去均值，六轴映射到有符号 8 位输入。
4. 模型使用长度 5、步长 2 的 Conv1D，接 ReLU、四段时间池化和分类层。权重为 INT8，累加为 INT32。保留时间分段使左右滑动的相反时序可区分。连续两个窗口同类后，经 ST-LINK 虚拟串口输出动作和整数分数差。

## 本机复现

需要 Python 3.10–3.12、NumPy、Zig 0.15.2。FreeRTOS 内核作为外部依赖下载。

```sh
python -m pip install -r requirements.txt
python tools/train.py
python tools/build.py --host
git clone --depth 1 --branch V11.1.0 https://github.com/FreeRTOS/FreeRTOS-Kernel.git FreeRTOS-Kernel
python tools/build.py --kernel FreeRTOS-Kernel
python tools/build.py --kernel FreeRTOS-Kernel --capture
```

如 Zig 未加入 PATH，向构建命令传入 `--zig /path/to/zig`。常规固件和原始数据采集固件分别输出到 `build/firmware/` 和 `build/capture/`，均生成 ELF 和 BIN。

## 接线与启动

| NUCLEO-F401RE | LSM6DSL 模块 |
| --- | --- |
| 3V3、GND | 3.3 V 供电和共地 |
| D15 / PB8 | SCL |
| D14 / PB9 | SDA |
| D4 / PB5 | INT1 |
| 按模块说明设置 | CS 保持高电平启用 I²C，SA0 决定地址 |

固件依次探测 0x6A 和 0x6B。检查模块是否带有 I²C 上拉。使用 STM32CubeProgrammer 将 ELF 烧录至板卡，直接烧录 BIN 时地址为 0x08000000。串口设置为 **115200、8N1**，通过板载 ST-LINK 的虚拟串口读取。遇到持续的 `status,no_samples` 可检查电源、I²C 应答、INT1 连线及信号电平。调试时可从逻辑分析仪核对 I²C 事务和 DRDY 周期。

[NUCLEO-F401RE 接线手册](https://www.st.com/resource/en/user_manual/dm00105823-nucleo-f401re-user-manual-stmicroelectronics.pdf) · [LSM6DSL 数据手册](https://www.st.com/resource/en/datasheet/lsm6dsl.pdf) · [FreeRTOS Kernel V11.1.0](https://github.com/FreeRTOS/FreeRTOS-Kernel/tree/V11.1.0)

## 采集真实数据并重新训练

采集版会输出 `sample,sequence,ax,ay,az,gx,gy,gz`。用串口工具保存文本，固定模块方向并分别录制每个类别。先截取对应类别的有效动作段，再用以下工具构建非重叠窗口。训练和验证使用分别录制的会话，避免同一动作片段同时进入两组。

```sh
python tools/windows_from_capture.py captures/train-left.txt captures/train.csv --label left --append
python tools/windows_from_capture.py captures/validation-left.txt captures/validation.csv --label left --append
python tools/train.py --train captures/train.csv --validation captures/validation.csv
python tools/build.py --host --kernel FreeRTOS-Kernel
```

左、右方向取决于模块 X 轴安装方向。训练文件要求四类齐全，验证文件建议包含不同人的动作和传感器安装偏差。

## 验证范围

仓库中的默认模型由合成 IMU 波形训练。持出的 240 个合成窗口用于检查分类逻辑与定点实现，模型适用性需由实机采样和独立验证集确定。现场延迟需要将传感器采样、滑窗和输出去抖一起计入，单次模型运算耗时需单独测量。

[本机验证和合成模型结果](validation/README.md)
