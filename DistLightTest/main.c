#include "stm32f10x.h"                  // Device header
#include "Timer.h"
#include "PWM.h"

/**
  * 距离指示灯测试工程（DistLightTest）
  * ---------------------------------------------------------------------------
  * 被测对象：PB0 = TIM3_CH3 = 距离灯 红阳极，PB1 = TIM3_CH4 = 距离灯 绿阳极
  *          （双色共阴 LED，红+绿同亮 = 黄色混色，与产品 PWM_SetDist 约定一致）
  * 复用产品驱动：PWM.c（1kHz PWM，占空比 0~1000‰）、Timer.c（1ms 节拍）
  * 用途：只验证红/绿/黄三色点亮状况，不依赖超声波、不涉及主机。
  * 上电自动循环执行自检序列：
  *   T1  红色常亮 1.5s      —— 红通道（PB0）
  *   T2  绿色常亮 1.5s      —— 绿通道（PB1）
  *   T3  黄色常亮 1.5s      —— 红+绿同时亮（混色）
  *   每档之间全灭 500ms 便于区分阶段，每轮间隔 2s 自动重复
  * 注：产品实际运行时黄色由距离.csv 颜色表按比例混色（如红 255/绿 255），
  *     本测试只验证三色通路，全部用 100% 占空比。
  */

#define DIST_DUTY_ON	1000			// 全亮占空比（100%）
#define DIST_DUTY_OFF	0				// 熄灭占空比
#define STEP_MS			1500			// 每个颜色档位停留时间
#define GAP_MS			500				// 档位之间全灭时间（便于区分阶段）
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
  * 函    数：距离灯红/绿占空比设置（产品 API 封装）
  * 参    数：Red   红色占空比（PB0），范围：0~1000
  * 参    数：Green 绿色占空比（PB1），范围：0~1000
  * 返 回 值：无
  */
static void Dist_Show(uint16_t Red, uint16_t Green)
{
	PWM_SetDist(Red, Green);				// PB0 红 / PB1 绿
}

/**
  * 函    数：上电自检序列
  * 参    数：无
  * 返 回 值：无
  */
static void Dist_SelfTest(void)
{
	/*T1：红色常亮，验证红通道（PB0）*/
	Dist_Show(DIST_DUTY_ON, DIST_DUTY_OFF);
	Test_DelayMs(STEP_MS);
	Dist_Show(DIST_DUTY_OFF, DIST_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	/*T2：绿色常亮，验证绿通道（PB1）*/
	Dist_Show(DIST_DUTY_OFF, DIST_DUTY_ON);
	Test_DelayMs(STEP_MS);
	Dist_Show(DIST_DUTY_OFF, DIST_DUTY_OFF);
	Test_DelayMs(GAP_MS);

	/*T3：黄色常亮（红+绿同时全亮混色）*/
	Dist_Show(DIST_DUTY_ON, DIST_DUTY_ON);
	Test_DelayMs(STEP_MS);
	Dist_Show(DIST_DUTY_OFF, DIST_DUTY_OFF);
	Test_DelayMs(GAP_MS);
}

int main(void)
{
	/*模块初始化（PWM 先初始化，保证上电瞬间距离灯为灭）*/
	PWM_Init();			// 灯光 PWM（含 TIM3 距离灯通道 PB0/PB1）
	Timer_Init();		// TIM1 1ms 节拍

	while (1)
	{
		/*自检序列循环执行，便于反复观察三色点亮状况*/
		Dist_SelfTest();
		Test_DelayMs(LOOP_PAUSE_MS);
	}
}
