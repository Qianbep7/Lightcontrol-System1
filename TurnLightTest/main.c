#include "stm32f10x.h"                  // Device header
#include "Timer.h"
#include "PWM.h"

/**
  * 转向灯测试工程（TurnLightTest）
  * ---------------------------------------------------------------------------
  * 被测对象：PB6 = TIM4_CH1 = 左转向灯（AO3400A），PB7 = TIM4_CH2 = 右转向灯（AO3400A）
  * 复用产品驱动：PWM.c（1kHz PWM，占空比 0~1000‰）、Timer.c（1ms 节拍）
  * 用途：只验证硬件连接，不涉及主机通信。上电自动循环执行自检序列：
  *   T1  左右同时双闪（250ms 亮 / 250ms 灭 ×3，与产品 500ms 闪烁节奏一致）
  *        —— 验证两路输出是否正常
  *   T2  仅左闪 2 次 → 仅右闪 2 次     —— 验证左右通道对应关系（有无接反）
  *   每轮间隔 2s 自动重复，便于反复观察
  * 产品行为参照：转向灯亮 = 100% 占空比，灭 = 0（PWM_SetTurn 约定）
  */

#define TURN_DUTY_ON	1000			// 转向灯亮占空比（100%，与产品一致）
#define TURN_DUTY_OFF	0				// 熄灭占空比
#define TURN_BLINK_MS	250				// 亮 250ms / 灭 250ms（500ms 周期，与产品一致）
#define LOOP_PAUSE_MS	2000			// 每轮自检之间的暂停时间

/**
  * 函    数：毫秒延时（基于 1ms 节拍，阻塞式，仅测试程序使用）
  * 参    数：ms 延时时长
  * 返 回 值：无
  */
static void Test_DelayMs(uint32_t ms)
{
	uint32_t start = Timer_TickMs;			// 记录起始节拍（uint32 回绕安全）
	while (Timer_TickMs - start < ms);		// 等待时间到
}

/**
  * 函    数：转向灯双通道开关设置
  * 参    数：LeftOn  左转向灯（PB6/TIM4_CH1）开关，0 灭 / 1 亮
  * 参    数：RightOn 右转向灯（PB7/TIM4_CH2）开关，0 灭 / 1 亮
  * 返 回 值：无
  * 注意事项：直接操作 TIM4 通道寄存器，用于单独验证左右通道
  */
static void Turn_SetLR(uint8_t LeftOn, uint8_t RightOn)
{
	TIM_SetCompare1(TIM4, LeftOn  ? TURN_DUTY_ON : TURN_DUTY_OFF);	// PB6 左转向灯
	TIM_SetCompare2(TIM4, RightOn ? TURN_DUTY_ON : TURN_DUTY_OFF);	// PB7 右转向灯
}

/**
  * 函    数：转向灯闪烁若干次（亮灭各 250ms）
  * 参    数：LeftOn  左转向灯是否参与闪烁
  * 参    数：RightOn 右转向灯是否参与闪烁
  * 参    数：Times   闪烁次数
  * 返 回 值：无
  */
static void Turn_Blink(uint8_t LeftOn, uint8_t RightOn, uint8_t Times)
{
	uint8_t i;
	for (i = 0; i < Times; i++)
	{
		Turn_SetLR(LeftOn, RightOn);
		Test_DelayMs(TURN_BLINK_MS);
		Turn_SetLR(0, 0);
		Test_DelayMs(TURN_BLINK_MS);
	}
}

/**
  * 函    数：上电自检序列
  * 参    数：无
  * 返 回 值：无
  */
static void Turn_SelfTest(void)
{
	/*T1：左右同时双闪 3 次，验证两路输出正常*/
	Turn_Blink(1, 1, 3);
	Test_DelayMs(500);

	/*T2：仅左闪 2 次 → 仅右闪 2 次，检查左右通道有无接反*/
	Turn_Blink(1, 0, 2);
	Test_DelayMs(500);
	Turn_Blink(0, 1, 2);
	Test_DelayMs(500);

	Turn_SetLR(0, 0);					// 全灭，本轮自检结束
}

int main(void)
{
	/*模块初始化（PWM 先初始化，保证上电瞬间转向灯为灭）*/
	PWM_Init();			// 灯光 PWM（含 TIM4 转向灯通道 PB6/PB7）
	Timer_Init();		// TIM1 1ms 节拍

	while (1)
	{
		/*自检序列循环执行，便于反复观察硬件连接*/
		Turn_SelfTest();
		Test_DelayMs(LOOP_PAUSE_MS);
	}
}
