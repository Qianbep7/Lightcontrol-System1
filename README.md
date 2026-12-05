# 灯光控制系统(STM32F103C8T6)

基于 STM32F103C8T6 的智能车灯光控制系统:实现尾灯/刹车灯、大灯、示廓灯、转向灯、距离灯与电源状态指示,并通过 USART2 与主机(RK3588 / PC)通信。
针对智能车项目中：灯光系统作为模块之一，我选择主机接收stm32发送的刹车请求后向底盘驱动发送停车指令，转向灯的控制则是由主机驾驶逻辑控制发送相应指令，而stm32会基于8路超声波反馈进行指令发送，因项目需求而异

## 功能一览

| 功能 | 实现 |
|---|---|
| 尾灯/刹车灯 | PA10/PA11,TIM1_CH3/CH4(PT4115 驱动)。常亮 20% PWM;刹车 100%;近距离障碍 4Hz 全亮闪烁并请求主机刹车 |
| 大灯 | PA8/PA9,TIM1_CH1/CH2(PT4115 驱动),主机指令开关,100% 亮度 |
| 示廓灯 | PA6/PA7,TIM3_CH1/CH2(AO3400A),主机指令开关,上限 50% 亮度 |
| 转向灯 | PB6/PB7,TIM4_CH1/CH2(AO3400A),主机指令开关,500ms 闪烁 |
| 距离灯 | PB0 红 / PB1 绿(双色共阴 LED),按 8 路超声波最小有效距离查颜色表,档位间线性插值 |
| 超声波测距 | 8 路 HC-SR04,4 条回波线"线或"汇合接入 TIM2 输入捕获,轮询测量 |
| 电源监测 | PA0(ADC1_IN0)采样电池电压,正常→绿灯、低电→蓝灯、故障→红灯并请求主机刹车 |
| 主机通信 | USART2,9600 8N1,单字节指令下行,ASCII 状态行上行 |

## 目录结构

```
light_control_system1/
├── User/         用户层:main.c 业务逻辑、PID、中断服务
├── Hardware/     硬件驱动:灯光 PWM、超声波、电源监测、串口、OLED、编码器等
├── System/       系统层:Delay(SysTick 延时)、Timer(TIM1 1ms 节拍)
├── Library/      ST 标准外设库 V3.5.0(只读,未修改)
├── Start/        启动文件、core_cm3、system_stm32f10x
├── Host/         主机端程序:light_host.py(RK3588 ROS)、host_test.py(Windows/Linux 联调)
├── DistLightTest/ 等 5 个测试工程:各灯光单板自检(Keil 子工程)
├── tools/        J-Link/调试器排查辅助脚本
├── Project.uvprojx  主工程(Keil MDK5)
└── README.md
```

## 通信协议(USART2,9600 8N1)

**主机 → 本机(单字节指令):**

| 指令 | 功能 |
|---|---|
| `B` / `b` | 刹车灯 开(100%)/ 关(20%) |
| `H` / `h` | 大灯 开 / 关 |
| `P` / `p` | 示廓灯 开(50%)/ 关 |
| `L` / `l` | 左转向灯 开 / 关 |
| `R` / `r` | 右转向灯 开 / 关(L、R 同开 = 双闪) |

**本机 → 主机(ASCII 行):**

| 上报 | 含义 |
|---|---|
| `PWR:OK` | 电源正常(状态切换时) |
| `PWR:LOW` | 低电(状态切换时) |
| `PWR:FAULT` | 电源故障(状态切换时) |
| `BRK` | 请求主机刹车(电源故障每 1s 重发;近距离障碍每 500ms 重发) |

## 构建方法

1. 安装 Keil MDK5(ARM Compiler 5/6,标准外设库已随工程附带)。
2. 打开 `Project.uvprojx`,编译后通过 ST-Link / J-Link 烧录。
3. 测试工程(DistLightTest 等)为独立 uvprojx,上电自动执行自检序列,与主工程互不干扰。

## 主机端程序

- `Host/light_host.py`:RK3588(LubanCat)ROS 节点,收发灯光指令,收到 `BRK` 后发布 `/chassis/brake_request` 由底盘节点停车。
- `Host/host_test.py`:PC 端联调脚本,交互式逐项验证灯光功能。
- 依赖:`pip install pyserial`(host_test.py),`pyserial + ROS2`(light_host.py)。

## 电源监测阈值

见 `Hardware/Power.c` 头部注释,默认:< 10.8V 低电、< 9.6V 故障、≥ 13.2V 过压故障,均带迟滞与消抖,可按实际电源调整。

## 许可

- `Library/`、`Start/` 为 ST 标准外设库 V3.5.0(© STMicroelectronics)。
- `Hardware/OLED.c`、`OLED_Data.c` 为江协科技 OLED 驱动 V2.0。
- 其余代码为本项目原创。
