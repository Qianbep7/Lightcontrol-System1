#ifndef __MOTOR_H
#define __MOTOR_H

/**
  * 直流电机模块（遗留模块，未加入当前工程编译）
  * 引脚：PB12/PB13 方向控制，PWM 调速
  * 注意：Motor.c 依赖旧版 PWM 驱动接口（PWM_SetCompare1），
  *       与当前 PWM.c（灯光专用）不兼容，如需使用需先适配接口
  */

void Motor_Init(void);			// 电机初始化（方向引脚 + 底层 PWM）
void Motor_SetPWM(int8_t PWM);	// 设置电机速度，范围：-100~100（负数为反转）

#endif
