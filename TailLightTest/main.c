#include "stm32f10x.h"                  // Device header
#include "Timer.h"
#include "PWM.h"

/**
  * 尾灯/刹车灯测试工程（TailLightTest）
  * ---------------------------------------------------------------------------
  * 被测对象：PA10 = TIM1_CH3 = 左尾灯/刹车灯（PT4115 DIM），
  *           PA11 = TIM1_CH4 = 右尾灯/刹车灯（PT4115 DIM）
  * 复用产品驱动：PWM.c（1kHz PWM，占空比 0~1000‰）、Timer.c（1ms 节拍）
  * 用途：只验证硬件连接，不涉及主机通信。上电自动循环执行自检序列：
  *   T1  左右同时 20% 常亮 1.5s        —— 正常尾灯档（产品 TAIL_DUTY_NORMAL = 200）
  *   T2  左右同时 100% 常亮 1.5s       —— 刹车档（产品 TAIL_DUTY_BRAKE = 1000）
  *   T3  仅左 20% → 仅右 20%           —— 验证左右通道对应关系（有无接反）
  *   T4  4Hz 全亮闪烁 8 个周期          —— 近距离警示档（产品 250ms 周期亮 125ms/灭 125ms）
  *   每轮间隔 2s 自动重复，便于反复观察
  * 产品行为参照（业务逻辑.txt）：尾灯常亮 20%，刹车时 100%，
  *   障碍物 <20cm 时 4Hz 全亮闪烁并请求主机刹车（PWM_SetTail 约定，main.c 宏一致）
  */

#define TAIL_DUTY_NORMAL	200			// 尾灯常亮占空比 20%（与产品一致）
#define TAIL_DUTY_BRAKE		1000		// 刹车占空比 100%（与产品一致）
#define TAIL_DUTY_OFF		0			// 熄灭占空比
#define STEP_MS				1500		// 每个档位停留时间
#define GAP_MS				500			// 档位之间全灭时间（便于区分阶段）
#define LOOP_PAUSE_MS		2000		// 每轮自检之间的暂停时间
#define BLINK_PERIOD_MS		250			// T4 闪烁周期 4Hz（与产品 TAIL_BLINK_PERIOD_MS 一致）
#define BLINK_ON_MS			125			// T4 周期内亮 125ms / 灭 125ms
#define BLINK_CYCLES		8			// T4 闪烁周期数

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
  * 函    数：尾灯双通道占空比设置
  * 参    数：Left  左尾灯（PA10/TIM1_CH3）占空比，范围：0~1000
  * 参    数：Right 右尾灯（PA11/TIM1_CH4）占空比，范围：0~1000
  * 返 回 值：无
  * 注意事项：直接操作 TIM1 通道寄存器，用于单独验证左右通道；
  *           左右同值时可与 PWM_SetTail（产品 API）交叉验证
  */
static void Tail_SetLR(uint16_t Left, uint16_t Right)
{
	TIM_SetCompare3(TIM1, Left);			// PA10 左尾灯/刹车灯
	TIM_SetCompare4(TIM1, Right);			// PA11 右尾灯/刹车灯
}

/**
  * 函    数：上电自检序列
  * 参    数：无
  * 返 回 值：无
  */
static void Tail_SelfTest(void)
{
	uint8_t i;

	/*T1：正常尾灯档——左右同时 20% 常亮*/
	Tail_SetLR(TAIL_DUTY_NORMAL, TAIL_DUTY_NORMAL);
	Test_DelayMs(STEP_MS);
	Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	/*T2：刹车档——左右同时 100% 常亮（明显亮于 T1）*/
	Tail_SetLR(TAIL_DUTY_BRAKE, TAIL_DUTY_BRAKE);
	Test_DelayMs(STEP_MS);
	Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	/*T3：仅左 20% → 仅右 20%，检查左右通道有无接反*/
	Tail_SetLR(TAIL_DUTY_NORMAL, TAIL_DUTY_OFF);
	Test_DelayMs(STEP_MS);
	Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_NORMAL);
	Test_DelayMs(STEP_MS);
	Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	/*T4：近距离警示档——4Hz 全亮闪烁（亮 125ms / 灭 125ms，全亮档）*/
	for (i = 0; i < BLINK_CYCLES; i ++)
	{
		Tail_SetLR(TAIL_DUTY_BRAKE, TAIL_DUTY_BRAKE);
		Test_DelayMs(BLINK_ON_MS);
		Tail_SetLR(TAIL_DUTY_OFF, TAIL_DUTY_OFF);
		Test_DelayMs(BLINK_PERIOD_MS - BLINK_ON_MS);
	}
}

int main(void)
{
	/*模块初始化（PWM 先初始化，保证上电瞬间尾灯为灭）*/
	PWM_Init();			// 灯光 PWM（含 TIM1 尾灯通道 PA10/PA11，并使能 MOE）
	Timer_Init();		// TIM1 1ms 节拍

	while (1)
	{
		/*自检序列循环执行，便于反复观察硬件连接*/
		Tail_SelfTest();
		Test_DelayMs(LOOP_PAUSE_MS);
	}
}
