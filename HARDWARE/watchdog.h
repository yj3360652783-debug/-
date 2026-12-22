#ifndef __WATCHDOG_H
#define __WATCHDOG_H

#include "stm32f4xx.h"
#include <stdbool.h>

/**
 ******************************************************************************
 * @file    watchdog.h
 * @brief   软件心跳 + 独立看门狗(IWDG)健康监控
 *
 * @note 设计思想（工程级自恢复）：
 *   - 每个关键任务周期性调用 Watchdog_Beat(bit) 上报"我还活着"；
 *   - 独立的高优先级监控任务周期性检查所有心跳，
 *     全部正常才喂硬件看门狗；
 *   - 只要任一关键任务卡死（超过阈值未上报），监控任务停止喂狗，
 *     IWDG 溢出后自动复位整个系统，实现"卡死后自恢复"。
 ******************************************************************************
 */

/* 心跳位：每个关键任务占一个 bit —— 就像给每个任务发一个不同的"胸牌号" */
#define WD_BIT_CAN_SIM      0x01U  // 胸牌 1 号：CAN 模拟任务
#define WD_BIT_CAN_PARSE    0x02U  // 胸牌 2 号：CAN 解析任务
#define WD_BIT_SENSOR       0x04U  // 胸牌 4 号：传感器任务
#define WD_BIT_ALARM        0x08U  // 胸牌 8 号：告警任务
#define WD_BIT_DISPLAY      0x10U  // 胸牌 16 号：显示任务

/* 所有需要监控的关键任务：把上面所有胸牌"或"在一起，凑成一张完整名单 */
#define WD_ALL_BITS         (WD_BIT_CAN_SIM | WD_BIT_CAN_PARSE | \
                             WD_BIT_SENSOR  | WD_BIT_ALARM | WD_BIT_DISPLAY)  // 5 个任务一个都不少

/**
 * @brief 初始化看门狗监控模块（在调度器启动前调用）
 * @return true=成功
 */
bool Watchdog_Init(void);

/**
 * @brief 任务上报心跳（在任务循环里周期性调用）
 * @param bit: 该任务对应的 WD_BIT_xxx
 */
void Watchdog_Beat(uint32_t bit);

/**
 * @brief 监控任务函数：检查心跳并决定是否喂狗
 * @note 由 main.c 创建为 FreeRTOS 任务
 */
void Watchdog_MonitorTask(void *arg);

#endif
