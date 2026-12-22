#ifndef __CAN_SIM_H
#define __CAN_SIM_H

#include "stm32f4xx.h"
#include <stdbool.h>

/**
 ******************************************************************************
 * @file    can_sim.h
 * @brief   软件模拟 CAN 数据源
 *
 * @note
 *   该模块周期性生成学习用 CAN 帧，并通过 FreeRTOS 队列发送。
 *   你不接任何 CAN 硬件也能学习完整的数据链路。
 ******************************************************************************
 */

/**
 * @brief 创建 CAN 模拟帧队列
 * @return true=成功，false=失败
 */
bool CANSim_CreateQueue(void);  // 造一条装 CAN 帧的队列（传送带），成功返回 true

/**
 * @brief 获取 CAN 模拟帧队列句柄
 */
void *CANSim_GetQueueHandle(void);  // 返回传送带的"编号"，别人拿它才能从队列里取帧

/**
 * @brief 获取队列发送失败（队列已满）次数
 * @note 用于可观测性：该值持续增长说明消费者处理速度低于生产者，存在拥塞。
 */
uint32_t CANSim_GetQueueFullCount(void);  // 返回"队列满没送进去"的累计次数，数字一直涨说明下游处理不过来

/**
 * @brief CAN 模拟帧生成任务
 */
void CANSim_Task(void *arg);  // 后台不停造假 CAN 帧往队列里丢的任务；arg 是任务参数，本函数没用上它

#endif
