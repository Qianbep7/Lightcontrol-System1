#include "stm32f10x.h"                  // Device header
#include "Timer.h"
#include "Serial.h"
#include "PWM.h"

/**
  * 示廓灯测试工程（PosLightTest）
  * ---------------------------------------------------------------------------
  * 被测对象：PA6 = TIM3_CH1 = 左示廓灯（AO3400A），PA7 = TIM3_CH2 = 右示廓灯
  * 复用产品驱动：PWM.c（1kHz PWM，占空比 0~1000‰）、Timer.c（1ms 节拍）、
  *              Serial.c（USART2 主机通信，9600 8N1）
  *
  * 上电自动执行自检序列（约 6s）：
  *   T1  左右同时 500ms 闪烁 3 次      —— 验证两路输出是否正常
  *   T2  左单独亮 1s → 右单独亮 1s     —— 验证左右通道对应关系（有无接反）
  *   T3  呼吸渐变 0→40%→0 一个周期    —— 验证 PWM 调光通路
  * 自检结束后进入待命，响应 USART2 单字节指令：
  *   'P' / 'p'  左右同时 开 / 关（与产品协议一致，可直接接主机测试）
  *   '1' / '2'  仅左 / 仅右 亮
  *   '0'        全灭
  *   'S' / 's'  呼吸模式 开 / 停（停止时保持当前亮度）
  *   'T'        重新执行自检序列
  * 状态变化均通过串口回显，如 "POS:ON\r\n"
  */

#define POS_DUTY_ON		PWM_POS_DUTY_MAX		// 全亮占空比（40%）
#define POS_DUTY_OFF	0				// 熄灭占空比
#define SWEEP_PERIOD_MS	2000			// 呼吸周期 2s（1s 渐亮 + 1s 渐暗）
#define SWEEP_STEP_MS	5				// 自检呼吸渐变步进时间 5ms

static uint8_t  g_PosAll;				// 左右同时开关（'P'/'p'，产品协议）
static uint8_t  g_Only;					// 单独通道测试：0 无，1 仅左，2 仅右
static uint8_t  g_Sweep;				// 呼吸模式开关
static uint8_t  g_Hold;					// 保持模式：停止呼吸后保持当前亮度
static uint16_t g_HoldDuty;				// 保持的占空比

/**
  * 函    数：毫秒延时（基于 1ms 节拍，阻塞式，仅测试程序使用）
  * 参    数：ms 延时时长
  * 返 回 值：无
  * 注意事项：阻塞期间不响应串口指令，仅用于上电自检序列
  */
static void Test_DelayMs(uint32_t ms)
{
	uint32_t start = Timer_TickMs;			// 记录起始节拍（uint32 回绕安全）
	while (Timer_TickMs - start < ms);		// 等待时间到
}

/**
  * 函    数：示廓灯双通道占空比设置
  * 参    数：Left  左示廓灯（PA6/TIM3_CH1）占空比，范围：0~1000（示廓灯上限 40%，即 400）
  * 参    数：Right 右示廓灯（PA7/TIM3_CH2）占空比，范围：0~1000（示廓灯上限 40%，即 400）
  * 返 回 值：无
  * 注意事项：直接操作 TIM3 通道寄存器，用于单独验证左右通道；
  *           左右同值时可与 PWM_SetPos（产品 API）交叉验证
  */
static void Pos_SetLR(uint16_t Left, uint16_t Right)
{
	TIM_SetCompare1(TIM3, Left);			// PA6 左示廓灯
	TIM_SetCompare2(TIM3, Right);			// PA7 右示廓灯
}

/**
  * 函    数：上电自检序列
  * 参    数：无
  * 返 回 值：无
  */
static void Pos_SelfTest(void)
{
	uint16_t i, d;

	/*T1：左右同时 500ms 闪烁 3 次，验证两路输出正常*/
	Serial_SendString("T1:BLINK\r\n");
	for (i = 0; i < 3; i++)
	{
		PWM_SetPos(POS_DUTY_ON);			// 产品 API：左右同时全亮
		Test_DelayMs(250);
		PWM_SetPos(POS_DUTY_OFF);
		Test_DelayMs(250);
	}

	/*T2：左单独亮 1s → 右单独亮 1s，检查左右通道有无接反*/
	Serial_SendString("T2:LEFT\r\n");
	Pos_SetLR(POS_DUTY_ON, POS_DUTY_OFF);
	Test_DelayMs(1000);
	Pos_SetLR(POS_DUTY_OFF, POS_DUTY_OFF);
	Test_DelayMs(500);

	Serial_SendString("T2:RIGHT\r\n");
	Pos_SetLR(POS_DUTY_OFF, POS_DUTY_ON);
	Test_DelayMs(1000);
	Pos_SetLR(POS_DUTY_OFF, POS_DUTY_OFF);
	Test_DelayMs(500);

	/*T3：呼吸渐变一个周期（0 → 100% → 0），验证 PWM 调光通路*/
	Serial_SendString("T3:SWEEP\r\n");
	for (d = 0; d <= POS_DUTY_ON; d += 10)			// 渐亮：每 5ms 步进 1%
	{
		PWM_SetPos(d);
		Test_DelayMs(SWEEP_STEP_MS);
	}
	for (d = POS_DUTY_ON; d > 0; d -= 10)			// 渐暗：每 5ms 步退 1%
	{
		PWM_SetPos(d);
		Test_DelayMs(SWEEP_STEP_MS);
	}
	PWM_SetPos(POS_DUTY_OFF);

	Serial_SendString("T:OK\r\n");
	Serial_SendString("POS:READY\r\n");
}

/**
  * 函    数：串口指令处理
  * 参    数：cmd 接收到的一个字节指令
  * 返 回 值：无
  */
static void Pos_CmdHandle(uint8_t cmd)
{
	switch (cmd)
	{
		case 'P': g_Sweep = 0; g_Hold = 0; g_Only = 0; g_PosAll = 1;
		          Serial_SendString("POS:ON\r\n");   break;		// 左右同时开（产品协议）
		case 'p': g_Sweep = 0; g_Hold = 0; g_Only = 0; g_PosAll = 0;
		          Serial_SendString("POS:OFF\r\n");  break;		// 左右同时关（产品协议）
		case '1': g_Sweep = 0; g_Hold = 0; g_Only = 1; g_PosAll = 0;
		          Serial_SendString("POS:LEFT\r\n"); break;		// 仅左亮
		case '2': g_Sweep = 0; g_Hold = 0; g_Only = 2; g_PosAll = 0;
		          Serial_SendString("POS:RIGHT\r\n");break;		// 仅右亮
		case '0': g_Sweep = 0; g_Hold = 0; g_Only = 0; g_PosAll = 0;
		          Serial_SendString("POS:OFF\r\n");  break;		// 全灭
		case 'S': g_Sweep = 1; g_Hold = 0; g_Only = 0; g_PosAll = 0;
		          Serial_SendString("POS:SWEEP\r\n");break;		// 呼吸模式开
		case 's': g_Sweep = 0; g_Hold = 1;
		          Serial_SendString("POS:HOLD\r\n"); break;		// 呼吸停，保持当前亮度
		case 'T': Pos_SelfTest(); break;							// 重新自检
		default: break;												// 未知指令，忽略
	}
}

/**
  * 函    数：示廓灯状态更新（主循环调用）
  * 参    数：无
  * 返 回 值：无
  */
static void Pos_Update(void)
{
	if (g_Sweep)
	{
		/*呼吸模式：按 1ms 节拍生成 0→40%→0 三角波（1s 渐亮 + 1s 渐暗）*/
		uint32_t phase = Timer_TickMs % SWEEP_PERIOD_MS;
		uint16_t duty = (phase < 1000) ? (uint16_t)(phase * POS_DUTY_ON / 1000)
		                               : (uint16_t)((SWEEP_PERIOD_MS - phase) * POS_DUTY_ON / 1000);
		g_HoldDuty = duty;					// 记录当前占空比，供停止时保持
		PWM_SetPos(duty);
	}
	else if (g_Hold)
	{
		PWM_SetPos(g_HoldDuty);				// 保持停止呼吸时的亮度
	}
	else if (g_Only == 1)
	{
		Pos_SetLR(POS_DUTY_ON, POS_DUTY_OFF);	// 仅左亮
	}
	else if (g_Only == 2)
	{
		Pos_SetLR(POS_DUTY_OFF, POS_DUTY_ON);	// 仅右亮
	}
	else if (g_PosAll)
	{
		PWM_SetPos(POS_DUTY_ON);			// 左右同时全亮
	}
	else
	{
		Pos_SetLR(POS_DUTY_OFF, POS_DUTY_OFF);	// 全灭
	}
}

int main(void)
{
	/*模块初始化（PWM 先初始化，保证上电瞬间示廓灯为灭）*/
	PWM_Init();			// 灯光 PWM（含 TIM3 示廓灯通道 PA6/PA7）
	Timer_Init();		// TIM1 1ms 节拍
	Serial_Init();		// 测试回显 USART2（PA2/PA3）

	Serial_SendString("POS TEST V1.0\r\n");

	/*上电自检*/
	Pos_SelfTest();

	while (1)
	{
		/*1. 串口指令处理*/
		if (Serial_GetRxFlag())
		{
			Pos_CmdHandle(Serial_GetRxData());
		}

		/*2. 示廓灯状态更新（呼吸模式按 1ms 节拍刷新）*/
		Pos_Update();
	}
}
