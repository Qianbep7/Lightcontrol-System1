# 主机侧配置与联调说明

适用前提：板子已烧录**总业务逻辑**（主工程 `Project.uvprojx`），且已与主机接好 UART 线。

本目录文件：
| 文件 | 作用 |
|---|---|
| `host_test.py` | 主机测试工具（联调用，Windows/Linux 通用） |
| `light_host.py` | 正式主机程序（RK3588/LubanCat 上运行，自动响应电源上报做决策） |
| 本 README | 主机需要配置什么、烧录后怎么联调 |

---

## 一、接线检查（硬件）

| 板子 6P 排针 | 主机侧 |
|---|---|
| Pin2（PA2，板 TX） | 主机 RX |
| Pin3（PA3，板 RX） | 主机 TX |
| GND | GND |

注意：
- **必须共地**，TX/RX **交叉**接；
- 3.3V 电平（USB-TTL 拨到 3.3V 档）；
- **不要接 VCC**（板子由 12V 电源独立供电）。

---

## 二、主机需要配置什么

### A. Windows PC 当主机（当前联调用）

1. Python 3（本机已装 3.14.7，已装好 pyserial 3.5）；
   - 换机器时补一条：`pip install pyserial`
2. 确认串口号：设备管理器 → 端口(COM 和 LPT)
   - USB-TTL（CH340/CP2102）一般是 COM3/COM5 等；
   - CMSIS-DAP 仿真器自带的 CDC 串口是 **COM4**；
3. 运行自测：
   ```
   python Host\host_test.py --auto
   ```
   找不到串口时手动指定：`python Host\host_test.py --port COM4`

### B. RK3588（LubanCat）当主机（最终部署）

1. **启用串口**（二选一）：
   - 外接 USB-TTL（推荐）：即插即用，插入后出现 `/dev/ttyUSB0`，免改设备树；
   - 板载 UART：需按 LubanCat 官方文档在 `uEnv.txt`/设备树 overlay 里启用对应串口，并确认该口没有被内核 console 占用；
2. 安装串口库：`sudo apt install python3-serial`
3. 当前用户加入串口组：`sudo usermod -aG dialout $USER`，然后**重新登录**；
4. 回环自检（可选）：短接本机 TX/RX，
   `python3 -m serial.tools.miniterm /dev/ttyUSB0 9600`
   敲键盘有回显即串口自身正常；
5. 把整个 `Host/` 目录拷到主机上：
   - 先 `python3 host_test.py --auto` 联调；
   - 全部通过后，日常运行 `python3 light_host.py`（它自动处理 PWR:LOW / PWR:FAULT / BRK 上报，触发示廓、刹车、双闪）。

### C. 通用串口参数（两边必须一致）

**9600 8N1，无流控，无校验**（固件 `Hardware/Serial.c`）。
若改波特率，必须同步修改 `Serial.c` 和主机端 `--baud` 参数。

---

## 三、烧录总业务逻辑后的联调流程

1. 烧录主工程（UV4 CLI：`"D:\Keil5MDK\UV4\UV4.exe" -f Project.uvprojx -o flash.log`，日志出现 `Verify OK` 即成功）；
2. 板子上电（12V）：电源绿灯（PA1）应立即亮；
3. 主机运行 `python Host\host_test.py --scan` 确认串口打开；
4. 运行 `python Host\host_test.py --auto`，三段自测：
   - **A 段 主机指令灯控**：逐条发 B/b、H/h、P/p、L/l、R/r，肉眼核对灯光（11 项）；
   - **B 段 设备自主逻辑**：超声波近距离 → 尾灯 4Hz 警示闪烁、距离灯绿→黄→红渐变；
   - **C 段 上行上报链路**（需可调电源）：调压触发 PWR:LOW → PWR:FAULT+BRK → PWR:OK；
5. 全部通过后，主机切到正式程序 `light_host.py`。

---

## 四、协议速查表

主机 → 板（单字节指令，无换行）：

| 指令 | 动作 | 对应引脚 |
|---|---|---|
| `B` / `b` | 刹车灯 开(100%) / 关(20%) | PA10/PA11（TIM1_CH3/4） |
| `H` / `h` | 大灯 开 / 关 | PA8/PA9（TIM1_CH1/2） |
| `P` / `p` | 示廓灯 开(50%) / 关 | PA6/PA7（TIM3_CH1/2） |
| `L` / `l` | 左转向 开 / 关（500ms 闪烁） | PB6（TIM4_CH1） |
| `R` / `r` | 右转向 开 / 关（L、R 同开 = 双闪） | PB7（TIM4_CH2） |

板 → 主机（ASCII 行，`\r\n` 结尾）：

| 上报 | 含义 | 触发条件 |
|---|---|---|
| `PWR:OK` | 电源正常 | 状态切换：电压回到 ≥ 11.0V |
| `PWR:LOW` | 低电 | 状态切换：电压 < 10.8V（蓝/黄灯 PB8 亮） |
| `PWR:FAULT` | 电源故障 | 状态切换：电压 < 9.6V 或 ≥ 13.2V（红灯 PA12 亮） |
| `BRK` | 请求主机刹车 | 电源故障每 1s；近距离障碍（<20cm）每 500ms |

### 刹车链路（方案甲：MDR200 归底盘节点独占，2026-12-05 定稿）

依据 1739180279.pdf。端口归属与职责：

| 串口 | 归属进程 | 用途 |
|---|---|---|
| 灯光板（CP2102，`/dev/ttyUSB0`） | `light_host.py` | 灯光指令 + PWR/BRK 上报 |
| MDR200（CH340 USB转232，by-id `usb-1a86_USB_Serial-if00-port0`） | 底盘节点 `car_serial_bridge`（run.py） | 速度帧/刹车帧/心跳，**独占** |
| 转向电机（Lygion TTLSD，1Mbaud，by-id 见 steering.yaml） | 底盘节点 | 四轮转向 |

刹车链路（串口不冲突）：
```
灯光板 BRK（障碍<20cm 每500ms / 电源故障每1s）
  -> light_host.py 收 BRK：刹车灯100% + 双闪
  -> 发布 ROS 话题 /chassis/brake_request = True
  -> 底盘节点收到：强制下发刹车帧 AA 55 01 03 04 00 00 00 00 06 00 0D CC
     （50Hz 控制循环持续重发，抑制 cmd_vel）
BRK 停发超 2s 或 PWR:OK -> light_host.py 发布 False + 解除灯光
  -> 底盘节点恢复 ROS 自动控制
```

转向灯由驾驶逻辑决定（light_host.py 执行）：
- 优先 `/chassis/turn_signal`（Int32：0关 1左 2右 3双闪）
- 否则按 `/cmd_vel` 的 angular.z 推导（>0.2 rad/s 亮左，<-0.2 亮右，迟滞 0.1）

启动（light_host.py 需 ROS 环境）：
```bash
source ~/AMR/setup.bash
python3 light_host.py --port /dev/ttyUSB0
```

---

## 五、常见问题

1. **上电后没收到 `PWR:OK`** —— 正常现象。固件只在电源状态**切换**时上报，上电即正常不会发。想验证上行链路，用 `--auto` 的 C 段调压法（10.5V → 9.0V → 12V）。
2. **收不到任何上报** —— 查：TX/RX 是否交叉、是否共地、波特率是否 9600、COM 口是否选对、板子是否已上电。
3. **收到乱码** —— 波特率不一致，或 USB-TTL 电平档不对（用 3.3V 档）。
4. **发指令灯没反应** —— 板子烧录的是否是主工程（PosLightTest 等测试子工程的指令集不同）；尾灯 30% 常亮不明显时，先发 `B`（100%）对比。
5. **`BRK` 每 1 秒重复** —— 设计行为（防丢帧），故障解除、电压回升后自动停止。
6. **没接灯芯想验证信号** —— 万用表/示波器直接量上表引脚：常亮项有稳定占空比方波（1kHz），转向项占空比周期性变化。
