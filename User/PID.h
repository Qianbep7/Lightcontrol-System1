#ifndef __PID_H
#define __PID_H

/**
  * PID 模块：位置式 PID 控制器
  * 公式：Out = Kp×e0 + Ki×∫e + Kd×(e0 − e1)，输出限幅 [OutMin, OutMax]
  * 注意：Ki = 0 时积分项自动清零，便于调试；OutMax/OutMin 必须在使用前赋值
  */

typedef struct {
	float Target;	// 目标值
	float Actual;	// 实际值（由外部采样更新）
	float Out;		// PID 输出

	float Kp;		// 比例系数
	float Ki;		// 积分系数
	float Kd;		// 微分系数

	float Error0;	// 本次误差 = Target − Actual
	float Error1;	// 上次误差
	float ErrorInt;	// 误差积分（Ki = 0 时自动清零）

	float OutMax;	// 输出上限
	float OutMin;	// 输出下限
} PID_t;

void PID_Update(PID_t *p);	// 执行一次 PID 计算并更新结构体，应先赋值 Target、Actual 与各系数

#endif
