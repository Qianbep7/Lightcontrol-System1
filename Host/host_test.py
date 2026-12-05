#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
灯光控制系统 —— 主机测试工程（Windows / Linux 通用）
=====================================================
用途：板子烧录总业务逻辑（Project.uvprojx）后，在主机侧逐项验证
      「主机 <-> 板」UART 链路与全部灯光功能。

接线（板 6P 排针，3.3V 电平，必须共地，不要接 VCC）：
  Pin2（PA2，板 TX）-> 主机 RX
  Pin3（PA3，板 RX）-> 主机 TX
  GND                -> GND

串口参数：9600 8N1（与固件 Serial.c 一致；改波特率两边要同步改）

协议（与 User/main.c 注释一致）：
  主机 -> 板（单字节）：
    B / b   刹车灯 开(100%) / 关(20%)
    H / h   大灯 开 / 关
    P / p   示廓灯 开(50%) / 关
    L / l   左转向灯 开 / 关
    R / r   右转向灯 开 / 关（L、R 同开 = 双闪）
  板 -> 主机（ASCII 行）：
    PWR:OK     电源正常（状态切换时）
    PWR:LOW    低电（状态切换时）
    PWR:FAULT  电源故障（状态切换时）
    BRK        请求主机刹车（电源故障每 1s；近距离障碍每 500ms）

用法：
  python host_test.py               交互模式：直接敲指令（如 H、b），板上报实时打印
  python host_test.py --auto        引导式整机自测（逐项观察，y/n 记录并汇总）
  python host_test.py --scan        只监听板上报（查上行链路是否通）
  python host_test.py --port COM4   指定串口（默认自动识别，多个串口时列出选择）

依赖：pip install pyserial
"""
import argparse
import queue
import sys
import threading
import time

import serial
from serial.tools import list_ports

BAUD_DEFAULT = 9600

CMD_HELP = """\
指令（直接输入单个字母后回车）：
  B / b   刹车灯 开(100%) / 关(20%)
  H / h   大灯 开 / 关
  P / p   示廓灯 开(50%) / 关
  L / l   左转向灯 开 / 关
  R / r   右转向灯 开 / 关
  a       进入自动全测
  s       进入纯监听模式（Ctrl+C 退出）
  q       退出
"""


def now():
    return time.strftime('%H:%M:%S')


class Link:
    """串口链路：后台线程收上报，send() 发单字节指令"""

    def __init__(self, port, baud):
        self.ser = serial.Serial(port, baud, bytesize=8, parity='N',
                                 stopbits=1, timeout=0.1)
        self.rx_queue = queue.Queue()      # 按行拆好的上报（供 wait_report 用）
        self.alive = True
        self.t = threading.Thread(target=self._read_loop, daemon=True)
        self.t.start()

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
                    print(f'[{now()}] 板->主机: {line}')
                    self.rx_queue.put(line)

    def send(self, cmd):
        """发一个单字节指令。例：link.send('H') 就是大灯开"""
        self.ser.write(cmd.encode())
        print(f'[{now()}] 主机->板: {cmd}')

    def wait_report(self, keyword, timeout_s):
        """等待包含 keyword 的上报行，返回该行内容；超时返回 None"""
        deadline = time.time() + timeout_s
        while time.time() < deadline:
            try:
                line = self.rx_queue.get(timeout=0.2)
            except queue.Empty:
                continue
            if keyword in line:
                return line
        return None

    def drain(self):
        """清空已收到的上报队列（每步测试前调用，排除上一步残留）"""
        while True:
            try:
                self.rx_queue.get_nowait()
            except queue.Empty:
                return

    def close(self):
        self.alive = False
        self.ser.close()


def choose_port(forced):
    """自动识别串口；多个候选时列出让用户选"""
    if forced:
        return forced
    ports = [p.device for p in list_ports.comports()]
    if not ports:
        sys.exit('未发现串口。请插入 USB-TTL（或 CMSIS-DAP），并在设备管理器里确认有 COM 口；\n'
                 '也可手动指定：python host_test.py --port COM4')
    if len(ports) == 1:
        return ports[0]
    print('发现多个串口：')
    for i, p in enumerate(ports, 1):
        print(f'  [{i}] {p}')
    sel = input('请输入序号（默认 1）：').strip()
    return ports[int(sel) - 1] if sel.isdigit() and 1 <= int(sel) <= len(ports) else ports[0]


# ================================================================ 交互模式
def run_interactive(link):
    print('交互模式：直接敲指令回车，板上报实时打印\n' + CMD_HELP)
    while True:
        try:
            raw = input('> ').strip()
        except (EOFError, KeyboardInterrupt):
            break
        if not raw:
            continue
        for ch in raw:
            if ch in 'BbHhPpLlRr':
                link.send(ch)
                time.sleep(0.15)            # 指令间隔，避免连续写入
            elif ch == 'a':
                run_auto(link)
            elif ch == 's':
                print('纯监听模式（Ctrl+C 退出）...')
                try:
                    while True:
                        time.sleep(1)
                except KeyboardInterrupt:
                    print()
            elif ch == 'q':
                return
            else:
                print(f'未知指令 {ch!r}，有效：B b H h P p L l R r / a / s / q')


# ================================================================ 自动全测
def ask(question):
    """返回 y(通过) / n(失败) / s(跳过) / q(中止)"""
    while True:
        a = input(f'{question}（y=通过 n=失败 s=跳过 q=中止）: ').strip().lower()
        if a in ('y', 'n', 's', 'q'):
            return a


# A 段：主机指令 -> 灯（(指令, 名称, 期望现象)）
A_STEPS = [
    ('b', '刹车关', '左右尾灯(PA10/11)回到 20% 常亮'),
    ('B', '刹车开', '左右尾灯 100% 全亮'),
    ('b', '刹车关', '尾灯回到 20% 常亮'),
    ('H', '大灯开', '左右大灯(PA8/9) 100% 全亮'),
    ('h', '大灯关', '大灯熄灭'),
    ('P', '示廓灯开', '左右示廓灯(PA6/7)以 50% 亮度点亮'),
    ('p', '示廓灯关', '示廓灯熄灭'),
    ('L', '左转向开', '左转向灯(PB6)闪烁（周期约 500ms）'),
    ('R', '右转向开', '右转向灯(PB7)同步闪烁 -> 双闪'),
    ('l', '左转向关', '仅右转向灯继续闪烁'),
    ('r', '右转向关', '转向灯全部熄灭'),
]

# B 段：设备自主逻辑（(操作, 期望现象)，不依赖主机）
B_STEPS = [
    ('把障碍物贴到任一超声波探头前（< 20cm）',
     '尾灯 4Hz 全亮闪烁警示（周期 250ms）'),
    ('障碍物由远到近缓慢靠近探头',
     '距离灯（PB0 红 / PB1 绿 双色共阴）由绿 -> 黄 -> 红渐变'),
    ('拿走所有障碍物',
     '距离灯熄灭，尾灯回 20% 常亮'),
]

# C 段：板 -> 主机上报链路（(操作, 等待关键字, 期望现象)，需可调电源）
C_STEPS = [
    ('把电源电压调到 10.5V 左右（低于 10.8V 阈值）',
     'PWR:LOW',
     '收到 "PWR:LOW"，低电指示灯（PB8）亮'),
    ('把电源电压调到 9.0V 左右（低于 9.6V 阈值）',
     'PWR:FAULT',
     '收到 "PWR:FAULT"，红灯（PA12）亮，随后每 1s 收到一条 "BRK"'),
    ('把电源电压调回 12V',
     'PWR:OK',
     '收到 "PWR:OK"，绿灯（PA1）亮，BRK 停止发送'),
]


def run_auto(link):
    print('\n================ 整机联调自测 ================')
    print('前提：板子已烧录总业务逻辑、12V 供电、灯组已接好')
    print('每步观察板子灯光后输入 y/n/s/q\n')
    results = []                            # (名称, PASS/FAIL/SKIP)
    aborted = False

    def record(a, name):
        """把本次回答记入结果，返回是否中止"""
        results.append((name, {'y': 'PASS', 'n': 'FAIL', 's': 'SKIP'}[a]))
        return a == 'q'

    # ---- A 段：主机下行指令 ----
    print('----- A 段：主机指令灯控 -----')
    for cmd, name, expect in A_STEPS:
        link.send(cmd)
        aborted = record(ask(f'[{name}] 已发 {cmd!r}，期望：{expect}'), name)
        if aborted:
            break

    # ---- B 段：设备自主逻辑 ----
    if not aborted:
        print('\n----- B 段：设备自主逻辑（超声波） -----')
        for action, expect in B_STEPS:
            aborted = record(ask(f'操作：{action}\n期望：{expect}'), f'自主逻辑: {action}')
            if aborted:
                break

    # ---- C 段：上行上报链路 ----
    if not aborted:
        print('\n----- C 段：板 -> 主机上报链路（需要可调电源，没有可整段跳过） -----')
        for action, keyword, expect in C_STEPS:
            link.drain()
            print(f'操作：{action}')
            print(f'期望：{expect}')
            print('等待板上报（15 秒）...')
            line = link.wait_report(keyword, 15)
            if line:
                print(f'  [OK] 已收到: {line}')
                a = ask(f'[{keyword}] 板已上报，实际现象是否与期望一致')
            else:
                print(f'  [!!] 15 秒内未收到 {keyword}')
                a = ask(f'[{keyword}] 未收到上报')
            aborted = record(a, f'上报: {keyword}')
            if aborted:
                break
            if a == 's':
                print('  提示：跳过本项后请把电压调回 12V 再继续')
                time.sleep(1)

    # ---- 汇总 ----
    print('\n================ 测试汇总 ================')
    for name, r in results:
        print(f'  [{r:4s}] {name}')
    n_pass = sum(1 for _, r in results if r == 'PASS')
    n_all = sum(1 for _, r in results if r != 'SKIP')
    print(f'通过 {n_pass}/{n_all} 项（跳过 {len(results) - n_all} 项）')
    print('注意：若测过 C 段，最后把电源电压调回 12V')


# ================================================================ 主入口
def main():
    ap = argparse.ArgumentParser(description='灯光控制系统 主机测试工具')
    ap.add_argument('--port', help='串口名，如 COM4 或 /dev/ttyUSB0（默认自动识别）')
    ap.add_argument('--baud', type=int, default=BAUD_DEFAULT)
    ap.add_argument('--auto', action='store_true', help='直接进入整机自测')
    ap.add_argument('--scan', action='store_true', help='只监听板上报')
    args = ap.parse_args()

    port = choose_port(args.port)
    print(f'打开串口 {port} @ {args.baud} 8N1 ...')
    try:
        link = Link(port, args.baud)
    except serial.SerialException as e:
        sys.exit(f'串口打开失败：{e}\n'
                 '检查：TX/RX 是否交叉、是否共地、板子是否上电、端口是否被其他程序占用')

    try:
        if args.auto:
            run_auto(link)
        elif args.scan:
            print('纯监听模式（Ctrl+C 退出），板上报将实时打印')
            while True:
                time.sleep(1)
        else:
            run_interactive(link)
    except KeyboardInterrupt:
        print()
    finally:
        link.close()


if __name__ == '__main__':
    main()
