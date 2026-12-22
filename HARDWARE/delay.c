/**
******************************************************************************
* @file    delay.c 
* @author  yj3360652783@126.com
* @version 
* @date    2026-11-18
* @brief   利用 SysTick 计数器的计数值实现微秒/毫秒级【阻塞式】延时
* @note    1、板子型号为：大越创新 STM32F407ZET6
		   2、只读取 SysTick 的 VAL/LOAD 寄存器，不修改它们，
		      因此不会扰乱 FreeRTOS 依赖的 SysTick 节拍；
		   3、这是"死等"式阻塞延时（CPU 空转），在 FreeRTOS 任务里
		      若要让出 CPU，应改用 vTaskDelay()；本延时主要用于
		      DHT11 这类对时序要求严格的驱动。
******************************************************************************
**/


#include "delay.h"

/**
 * @brief 微秒级延时（通过读取 SysTick 的 VAL 寄存器计数实现）
 * @param um: 要延时的微秒数
 * @note  SysTick 是向下计数的（从 LOAD 递减到 0 后重载），系统时钟 168MHz 下
 *        168 个时钟周期 ≈ 1us，所以累计计数达到 um*168 即表示延时 um 微秒。
 *        本函数只读取 VAL/LOAD，不修改 SysTick 寄存器，因此不会扰乱 FreeRTOS 的节拍。
 */
void delay_us(u32 um)
{
	int sum = 0;					// 累计计数：把每次读到的差值加起来，凑够时间就结束
	int load = SysTick->LOAD;		// 重载值：SysTick 数到 0 后会自动跳回这个数重新开始
	int told = 0;					// 上一次读到的 VAL 值（VAL = SysTick 当前计数值，只准读不准改）
	int tnew = 0;					// 这一次读到的 VAL 值，和 told 一比就知道过了多少拍
	
	told = SysTick->VAL;			// 先记下当前计数值，作为比较的起点
	
	/* 不停地读 VAL，把每次的时间差累加起来，直到够数才跳出循环 */
	while(1)
	{
		tnew = SysTick->VAL;   // 再读一次当前计数值
		if( tnew != told )   // 值变了才说明时间确实在往前走
		{
			/* SysTick 向下计数：tnew 小于 told 说明还在同一轮内 */
			if( tnew < told )					// tnew<told,一轮之内
				sum += told - tnew;   // 同一轮：两次相减就是流逝的拍数
			else
				sum += load - tnew + told;		// tnew>told,说明计数值已重载进入下一轮
			told = tnew;   // 把这次的值存起来，当下一次比较的起点
			/* 168MHz 下 168 个周期约 1us，累计达到 um*168 即延时结束 */
			if( sum >= um*168 )						//	延时时间已到，退出·循环
				break;
		}
	}
}


/**
 * @brief 毫秒级延时：通过循环调用 delay_us(1000) 实现
 * @param ms: 要延时的毫秒数
 * @note  注意这是阻塞式延时，在 FreeRTOS 任务中建议改用 vTaskDelay() 让出 CPU
 */
void delay_ms(u32 ms)
{
	/* 1ms = 1000us，循环 ms 次就累计延时 ms 毫秒 */
	while(ms--)
	{
		delay_us(1000);   // 1000us = 1ms
	}
}
