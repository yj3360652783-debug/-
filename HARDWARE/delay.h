/**
 ******************************************************************************
 * @file    delay.h
 * @brief   基于 SysTick 计数器的延时接口
 * @note    通过只读 SysTick 的 VAL 寄存器实现，不修改其重载值，
 *          因此不会破坏 FreeRTOS 的节拍。在 FreeRTOS 任务里延时
 *          应优先用 vTaskDelay()，本函数主要用于驱动时序（如 DHT11）。
 ******************************************************************************
 */

#ifndef _DELAY_H
#define _DELAY_H

#include "stm32f4xx.h"

void delay_us(uint32_t us);   /* 微秒级阻塞延时（168MHz 下约 168 个周期 = 1us） */
void delay_ms(uint32_t ms);   /* 毫秒级阻塞延时，内部循环调用 delay_us(1000) */

#endif
