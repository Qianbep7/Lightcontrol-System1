#include "stm32f10x.h"                  // Device header
#include "Timer.h"
#include "Serial.h"
#include "PWM.h"
#include "Sonic.h"
#include "Power.h"

/**
  * 灯光控制系统业务逻辑
  * ---------------------------------------------------------------------------
  * 1. 尾灯/刹车灯（PA10/PA11，TIM1_CH3/CH4）：
  *      常亮 20% PWM；刹车时 100% PWM。刹车指令来自主机（USART2）。
  *      任一方向超声波距离 < 20cm 时（未刹车），红色尾灯以 4Hz 全亮闪烁警示，
  *      同时向主机发送刹车请求（进入时立即发，之后每 500ms 重发防丢帧）。
  * 2. 电源指示灯：
  *      电源正常 → 绿 LED（PA1）亮；
  *      故障     → 红 LED（PA12）亮，并向主机发送刹车请求 "BRK\r\n"；
  *      低电     → 低电指示灯（PB8）亮。
  *      电压阈值见 Power.c。
  * 3. 距离灯（PB0 红 / PB1 绿，双色共阴 LED）：
  *      按 8 路超声波反馈的最小有效距离，对照 距离.csv 颜色表变色，
  *      相邻档位之间线性插值，无回波时全灭。
  * 4. 示廓灯：开/关（PWM 上限 50%）
  * 5. 转向灯：开/关 (500ms闪烁)，由主机控制
  * ---------------------------------------------------------------------------
  * 刹车系统业务（依据 1739180279.pdf）：
  *   本机发 "BRK\r\n"（近距离障碍或电源故障）→ 主机收到后通过 RS232 给
  *   MDR200 轮子驱动器下发刹车帧（AA 55 ... 06 00 0D CC）停车。
  * ==================== 主机通信协议（USART2，9600 8N1） ====================
  * 主机 → 本机（单字节指令）：
  *   'B' / 'b'	刹车开 / 关（尾灯 20% → 100%）
  *   'H' / 'h'	大灯开 / 关
  *   'P' / 'p'	示廓灯开 / 关（50% 亮度）
  *   'L' / 'l'	左转向灯开 / 关（500ms 闪烁）
  *   'R' / 'r'	右转向灯开 / 关（500ms 闪烁）
  * 本机 → 主机（ASCII 字符串）：
  *   "PWR:OK\r\n"		电源正常（状态切换时上报）
  *   "PWR:LOW\r\n"		低电（状态切换时上报）
  *   "PWR:FAULT\r\n"	电源故障（状态切换时上报）
  *   "BRK\r\n"			请求主机刹车：故障期间每 1s 重复；
  *                       近距离障碍期间每 500ms 重复
  * ======================================================================== */

#define TAIL_DUTY_NORMAL	200			// 尾灯常亮占空比 20%
#define TAIL_DUTY_BRAKE		1000		// 刹车时占空比 100%

#define TAIL_BLINK_DIST_CM	20			// 8 路最小有效距离 < 20cm 时，尾灯 4Hz 闪烁
#define TAIL_BLINK_PERIOD_MS	250		// 4Hz 闪烁周期（1000 / 4）
#define TAIL_BLINK_ON_MS	125			// 周期内亮 125ms / 灭 125ms

#define OBST_BRK_TX_MS		500			// 近距离障碍刹车请求发送间隔（防丢帧）

#define FAULT_AUTO_BRAKE	0			// 1：电源故障时本机尾灯也自动切 100%（除通知主机外）
										// 0：仅向主机发送刹车请求，由主机决定（需求默认）

static uint8_t g_Brake;					// 刹车状态（主机指令）
static uint8_t g_Head;					// 大灯开关
static uint8_t g_Pos;					// 示廓灯开关
static uint8_t g_TurnL;					// 左转向灯开关
static uint8_t g_TurnR;					// 右转向灯开关
static uint8_t g_ObstBrkActive;			// 近距离障碍刹车请求激活标志
static uint32_t g_ObstBrkLastTxTick;	// 上次发送障碍刹车请求的节拍

/**
  * 函    数：距离 → 红色分量（对照 距离.csv 颜色表，档位间线性插值）
  * 参    数：cm 距离，范围：2~500
  * 返 回 值：红色分量，范围：0~255
  * 颜色表：150cm→0；100cm→97；50cm→196；35cm→225；20cm→255
  */
static uint16_t DistTable_R(uint16_t cm)
{
	uint32_t r;
	if (cm >= 150)		{ r = 0; }										// ≥150cm：纯绿
	else if (cm >= 100)	{ r = 97UL * (150 - cm) / 50; }					// 100~150cm：绿 → 黄绿
	else if (cm >= 50)	{ r = 97 + 99UL * (100 - cm) / 50; }			// 50~100cm：黄绿 → 黄
	else if (cm >= 35)	{ r = 196 + 29UL * (50 - cm) / 15; }			// 35~50cm：黄 → 橙
	else if (cm >= 20)	{ r = 225 + 30UL * (35 - cm) / 15; }			// 20~35cm：橙 → 红
	else				{ r = 255; }									// <20cm：纯红
	return (uint16_t)r;
}

/**
  * 函    数：距离 → 绿色分量（对照 距离.csv 颜色表，档位间线性插值）
  * 参    数：cm 距离，范围：2~500
  * 返 回 值：绿色分量，范围：0~255
  * 颜色表：150cm→255；100cm→255；50cm→255；35cm→100；20cm→0
  */
static uint16_t DistTable_G(uint16_t cm)
{
	uint32_t g;
	if (cm >= 50)		{ g = 255; }									// ≥50cm：绿满
	else if (cm >= 35)	{ g = 100 + 155UL * (cm - 35) / 15; }			// 35~50cm：100 → 255
	else if (cm >= 20)	{ g = 100UL * (cm - 20) / 15; }					// 20~35cm：0 → 100
	else				{ g = 0; }										// <20cm：绿灭
	return (uint16_t)g;
}

/**
  * 函    数：距离灯更新
  * 参    数：无
  * 返 回 值：无
  * 注意事项：取 8 路超声波的最小有效距离（最近障碍物）映射颜色；
  *           全部无回波 → 全灭。0~255 分量换算为 0~1000 占空比（×1000/255）
  */
static void DistanceLight_Update(void)
{
	uint16_t cm = Sonic_GetMinDistance();
	if (cm == 0)
	{
		PWM_SetDist(0, 0);												// 无回波：全灭
	}
	else
	{
		PWM_SetDist((uint16_t)(DistTable_R(cm) * 1000 / 255),
		            (uint16_t)(DistTable_G(cm) * 1000 / 255));
	}
}

/**
  * 函    数：主机指令处理
  * 参    数：cmd 主机发来的一个字节指令
  * 返 回 值：无
  */
static void Host_CmdHandle(uint8_t cmd)
{
	switch (cmd)
	{
		case 'B': g_Brake = 1; break;		// 刹车开
		case 'b': g_Brake = 0; break;		// 刹车关
		case 'H': g_Head = 1;  break;		// 大灯开
		case 'h': g_Head = 0;  break;		// 大灯关
		case 'P': g_Pos = 1;   break;		// 示廓灯开
		case 'p': g_Pos = 0;   break;		// 示廓灯关
		case 'L': g_TurnL = 1; break;		// 左转向开
		case 'l': g_TurnL = 0; break;		// 左转向关
		case 'R': g_TurnR = 1; break;		// 右转向开
		case 'r': g_TurnR = 0; break;		// 右转向关
		default: break;						// 未知指令，忽略
	}
}

int main(void)
{
	uint8_t brake;
	uint16_t dist;

	/*模块初始化（PWM 先初始化，保证上电瞬间所有灯光为灭）*/
	PWM_Init();			// 灯光 PWM（TIM1/TIM3/TIM4）
	Timer_Init();		// TIM1 1ms 节拍（与 PWM 共用 TIM1 时基，参数一致）
	Serial_Init();		// 主机通信 USART2（PA2/PA3）
	Power_Init();		// 电池电压采样 + 电源指示灯
	Sonic_Init();		// 8 路超声波

	while (1)
	{
		/*1. 主机指令处理（USART2 中断接收，此处轮询标志位）*/
		if (Serial_GetRxFlag())
		{
			Host_CmdHandle(Serial_GetRxData());
		}

		/*2. 电源监测（内部按 50ms 周期采样，状态变化时自动亮灯/上报主机）*/
		Power_Update();

		/*3. 超声波轮询测距 + 距离灯变色*/
		Sonic_Cycle();					// 测一路（阻塞 ≤30ms），8 路循环
		DistanceLight_Update();			// 按最近障碍物距离映射颜色

		/*4. 尾灯/刹车灯：刹车 100% 常亮 > 近距离 4Hz 全亮闪烁 > 常亮 20%*/
		brake = g_Brake;
		if (FAULT_AUTO_BRAKE && Power_GetState() == POWER_FAULT) { brake = 1; }

		if (brake)
		{
			PWM_SetTail(TAIL_DUTY_BRAKE);						// 刹车优先级最高：100% 常亮
		}
		else
		{
			dist = Sonic_GetMinDistance();
			if (dist != 0 && dist < TAIL_BLINK_DIST_CM)		// 有回波且 < 20cm
			{
				/*4Hz = 250ms 周期：亮 125ms / 灭 125ms，全亮闪烁警示*/
				PWM_SetTail((Timer_TickMs % TAIL_BLINK_PERIOD_MS) < TAIL_BLINK_ON_MS
				            ? TAIL_DUTY_BRAKE : 0);
				/*刹车请求发主机：进入近距离时立即发，之后每 500ms 重发防丢帧*/
				if (!g_ObstBrkActive ||
				    (int32_t)(Timer_TickMs - g_ObstBrkLastTxTick) >= OBST_BRK_TX_MS)
				{
					Serial_SendString("BRK\r\n");
					g_ObstBrkActive = 1;
					g_ObstBrkLastTxTick = Timer_TickMs;
				}
			}
			else
			{
				g_ObstBrkActive = 0;							// 障碍解除，停止请求
				PWM_SetTail(TAIL_DUTY_NORMAL);					// 无近距离障碍：常亮 20%
			}
		}

		/*5. 大灯/示廓灯（扩展指令）*/
		PWM_SetHead(g_Head ? 1000 : 0);
		PWM_SetPos(g_Pos ? PWM_POS_DUTY_MAX : 0);

		/*6. 转向灯 500ms 闪烁（左右同时开即为双闪）*/
		PWM_SetTurn(g_TurnL && (Timer_TickMs % 500) < 250,
		            g_TurnR && (Timer_TickMs % 500) < 250);
	}
}
