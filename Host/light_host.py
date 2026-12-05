#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LubanCat(RK3588) 灯光控制主机端程序（方案甲：不直接操作 MDR200 串口）
--------------------------------------------------------------------------
接线（USB-TTL，3.3V 电平，共地，不接 VCC）：
  板 6P 排针 Pin2(PA2 板TX) -> USB-TTL RX
  板 6P 排针 Pin3(PA3 板RX) -> USB-TTL TX

职责划分（2026-12-05 定稿）：
  * 灯光板串口（默认 /dev/ttyUSB0）归本程序独占：收发灯光指令与 PWR/BRK 上报
  * MDR200 轮子驱动器串口归 AMR 底盘节点 car_serial_bridge（run.py）独占
  * 刹车链路：本程序收到 BRK -> 发布 ROS 话题 /chassis/brake_request=True，
    底盘节点收到后强制下发刹车帧（AA 55 ... 06 00 0D CC）停车；
    BRK 停发超 2s 或 PWR:OK -> 发布 False，底盘恢复 ROS 自动控制
  * 转向灯由驾驶逻辑决定：
      - 优先 /chassis/turn_signal（Int32：0关 1左 2右 3双闪）
      - 否则按 /cmd_vel 的 angular.z 推导（正=左转，带迟滞与超时）
  * 紧急刹车期间：刹车灯 100% + 双闪（L、R 同开，覆盖转向灯）
  * 示廓灯：上电即开（链路建立时发 P，此后每 5s 静默重发，
    防止板子单独掉电复位后状态丢失）

协议（9600 8N1，与固件一致）：
  主机 -> 板（单字节）：
    'B'/'b'  刹车灯 开(100%)/关(20%)
    'H'/'h'  大灯 开/关
    'P'/'p'  示廓灯 开(50%)/关
    'L'/'l'  左转向 开/关
    'R'/'r'  右转向 开/关（L、R 同开 = 双闪）
  板 -> 主机（ASCII 行）：
    PWR:OK    电源正常
    PWR:LOW   低电
    PWR:FAULT 电源故障（进入故障时发一次）
    BRK       请求主机刹车（电源故障每 1s；近距离障碍每 500ms）

用法（建议在 ROS 环境运行，否则刹车请求无法送达底盘）：
  source ~/AMR/setup.bash
  python3 light_host.py --port /dev/ttyUSB0
"""
import argparse
import threading
import time

import serial

try:
    import rclpy
    from rclpy.executors import SingleThreadedExecutor
    from rclpy.node import Node
    from std_msgs.msg import Bool, Int32
    from geometry_msgs.msg import Twist
    HAVE_ROS = True
except Exception:
    HAVE_ROS = False

PORT = '/dev/serial/by-id/usb-1a86_USB_Serial-if00-port0'   # 灯光板串口=CH340（实测：P/p 指令在该口生效）
BAUD = 9600

BRK_IDLE_TIMEOUT_S = 2.0        # BRK 停发超过该时长 -> 解除刹车（灯光 + 底盘）
POS_REASSERT_S = 5.0            # 示廓灯"上电即开"的静默重发间隔（防板子复位丢状态）
TURN_ON_RAD_S = 0.20            # |angular.z| 超过该值点亮转向灯
TURN_OFF_RAD_S = 0.10           # 低于该值熄灭（迟滞，防临界抖动）
TURN_CMD_TIMEOUT_S = 1.0        # /cmd_vel 停发超时 -> 转向灯灭
TURN_EXPLICIT_TIMEOUT_S = 3.0   # /chassis/turn_signal 消息超时 -> 回退 cmd_vel 推导

TURN_OFF, TURN_LEFT, TURN_RIGHT, TURN_HAZARD = 0, 1, 2, 3


class RosBridge:
    """ROS2 桥：发布刹车请求，订阅驾驶逻辑的转向决策（可选，无 ROS 则禁用）"""

    def __init__(self):
        rclpy.init()
        self.node = Node('light_bridge')
        self.brake_pub = self.node.create_publisher(Bool, '/chassis/brake_request', 1)
        self.node.create_subscription(Twist, '/cmd_vel', self._cmd_vel_cb, 1)
        self.node.create_subscription(Int32, '/chassis/turn_signal', self._turn_cb, 1)
        self.executor = SingleThreadedExecutor()
        self.executor.add_node(self.node)
        # 供主循环读取的缓存
        self.cmd_linear = 0.0
        self.cmd_yaw = 0.0
        self.cmd_stamp = None
        self.explicit_turn = None
        self.explicit_stamp = None
        print('[ROS] light_bridge 节点已启动：'
              '发布 /chassis/brake_request，订阅 /cmd_vel、/chassis/turn_signal')

    def _cmd_vel_cb(self, msg):
        self.cmd_linear = msg.linear.x
        self.cmd_yaw = msg.angular.z
        self.cmd_stamp = time.time()

    def _turn_cb(self, msg):
        if msg.data in (TURN_OFF, TURN_LEFT, TURN_RIGHT, TURN_HAZARD):
            self.explicit_turn = msg.data
            self.explicit_stamp = time.time()

    def spin_once(self):
        self.executor.spin_once(timeout_sec=0.05)

    def publish_brake(self, value):
        msg = Bool()
        msg.data = bool(value)
        self.brake_pub.publish(msg)
        print(f'[ROS] 刹车请求 -> {"True（底盘停车）" if value else "False（解除）"}')

    def close(self):
        self.node.destroy_node()
        rclpy.shutdown()


class LightLink:
    """灯光板串口链路：后台线程收上报，send() 发单字节指令"""

    def __init__(self, port=PORT, baud=BAUD, ros=None):
        self.ser = serial.Serial(port, baud, bytesize=8, parity='N',
                                 stopbits=1, timeout=0.1)
        self.ros = ros
        self.power = None           # 当前电源状态：'OK' / 'LOW' / 'FAULT'
        self.brake_sent = False     # 紧急刹车是否激活（灯光 + 底盘）
        self.last_brk_time = 0.0    # 最近一次收到 BRK 的时间
        self.turn_state = TURN_OFF  # 转向灯当前实际状态
        self.pos_on = False         # 示廓灯是否已开（只打一次日志）
        self.last_pos_tx = 0.0      # 上次静默重发示廓灯开的时间
        self.alive = True
        self.t = threading.Thread(target=self._read_loop, daemon=True)
        self.t.start()
        self._assert_pos()          # 上电即开示廓灯

    # ---------------------------------------------------------------- 接收
    def _read_loop(self):
        buf = b''
        while self.alive:
            try:
                buf += self.ser.read(64)
            except Exception:
                break                       # 串口断开，退出线程
            while b'\n' in buf:
                line, buf = buf.split(b'\n', 1)
                line = line.strip().decode(errors='ignore')
                if line:
                    print(f'[RX] {line}')
                    self.on_report(line)

    # ---------------------------------------------------------------- 发送
    def send(self, cmd):
        """发一个单字节指令。例：link.send('H') 就是给板子发大灯开"""
        self.ser.write(cmd.encode())
        print(f'[TX] {cmd}')

    # ---------------------------------------------------------------- 示廓灯
    def _assert_pos(self):
        """上电即开示廓灯；静默重发（仅状态变化时打日志）"""
        self.ser.write(b'P')
        if not self.pos_on:
            self.pos_on = True
            print('[TX] P（上电默认示廓灯开）')

    # ---------------------------------------------------------------- 转向灯
    def _apply_turn(self, state):
        """把转向灯切换到目标状态（只发变化位）"""
        if state == self.turn_state:
            return
        if state in (TURN_OFF, TURN_RIGHT):
            self.send('l')
        else:
            self.send('L')
        if state in (TURN_OFF, TURN_LEFT):
            self.send('r')
        else:
            self.send('R')
        self.turn_state = state

    def _turn_target(self, now):
        """驾驶逻辑决定转向灯：显式话题优先，否则按 /cmd_vel angular.z 推导"""
        ros = self.ros
        if ros is None:
            return TURN_OFF
        if (ros.explicit_turn is not None
                and ros.explicit_stamp is not None
                and now - ros.explicit_stamp <= TURN_EXPLICIT_TIMEOUT_S):
            return ros.explicit_turn
        if ros.cmd_stamp is None or now - ros.cmd_stamp > TURN_CMD_TIMEOUT_S:
            return TURN_OFF
        yaw = ros.cmd_yaw
        # 迟滞：已亮的转向灯在阈值回落带内保持
        if self.turn_state == TURN_LEFT and yaw > TURN_OFF_RAD_S:
            return TURN_LEFT
        if self.turn_state == TURN_RIGHT and yaw < -TURN_OFF_RAD_S:
            return TURN_RIGHT
        if yaw > TURN_ON_RAD_S:
            return TURN_LEFT          # 正角速度 = 左转
        if yaw < -TURN_ON_RAD_S:
            return TURN_RIGHT
        return TURN_OFF

    # ------------------------------------------------- 反馈 -> 决策（核心）
    def on_report(self, line):
        """根据板的反馈自主决策。机器车的"条件反射"都写在这里"""
        if line == 'PWR:OK':
            self.power = 'OK'
            self._release_brake()       # 电源恢复 -> 解除刹车 + 底盘刹车请求
        elif line == 'PWR:LOW':
            self.power = 'LOW'
            self.send('P')              # 低电 -> 亮示廓灯警示
        elif line == 'PWR:FAULT':
            self.power = 'FAULT'
            self._emergency_brake()
        elif line == 'BRK':
            self._emergency_brake()     # 故障每 1s / 障碍每 500ms 重复，内部防刷

    def _emergency_brake(self):
        self.last_brk_time = time.time()
        if not self.brake_sent:
            self.send('B')              # 刹车灯 100%
            self._apply_turn(TURN_HAZARD)   # 双闪（覆盖转向灯）
            self.brake_sent = True
        if self.ros:
            self.ros.publish_brake(True)    # 请求底盘节点下发停车帧

    def _release_brake(self):
        if self.brake_sent:
            self.send('b')              # 尾灯回 20%
            self.brake_sent = False
            self._apply_turn(self._turn_target(time.time()))   # 转向灯交还驾驶逻辑
        if self.ros:
            self.ros.publish_brake(False)

    def tick(self):
        """主循环调用：BRK 停发超时 -> 解除刹车；平时刷新转向灯与示廓灯"""
        now = time.time()
        try:
            if self.brake_sent and now - self.last_brk_time > BRK_IDLE_TIMEOUT_S:
                print('[BRK] 停发超时，解除刹车')
                self._release_brake()
            elif not self.brake_sent:
                self._apply_turn(self._turn_target(now))
            # 示廓灯上电即开：周期性静默重发，防止板子单独复位后状态丢失
            if now - self.last_pos_tx >= POS_REASSERT_S:
                self._assert_pos()
                self.last_pos_tx = now
        except serial.SerialException:
            pass    # 串口断开，由外层重连逻辑处理

    def close(self):
        self.alive = False
        self.ser.close()


def main():
    ap = argparse.ArgumentParser(description='灯光控制主机端程序（RK3588，方案甲）')
    ap.add_argument('--port', default=PORT, help=f'灯光板串口名（默认 {PORT}）')
    ap.add_argument('--baud', type=int, default=BAUD)
    args = ap.parse_args()

    ros = None
    if HAVE_ROS:
        try:
            ros = RosBridge()
        except Exception as e:
            print(f'[ROS] 初始化失败（{e}），刹车请求无法送达底盘，仅控灯')
    else:
        print('[ROS] 当前环境无 ROS2，刹车请求无法送达底盘，仅控灯')

    # 板子可能后于程序上电：串口不存在时循环重连
    while True:
        try:
            link = LightLink(args.port, args.baud, ros)
        except serial.SerialException as e:
            print(f'等待串口 {args.port} ... ({e})')
            time.sleep(2)
            continue

        while True:
            time.sleep(0.1)
            if ros:
                ros.spin_once()         # 收取 cmd_vel / turn_signal
            link.tick()                 # 刹车看门狗 + 转向灯刷新
            if not link.t.is_alive():   # 串口断开（拔线/板重启）
                break

        link.close()
        print('串口断开，2 秒后重连 ...')
        time.sleep(2)


if __name__ == '__main__':
    main()
