#ifndef __VEHICLE_CONFIG_H
#define __VEHICLE_CONFIG_H

#include "stm32f4xx.h"

/**
 ******************************************************************************
 * @file    vehicle_config.h
 * @brief   车载数据监控终端的全局配置开关与阈值
 *
 * @note
 *   本工程默认使用“软件模拟 CAN 数据源”，不依赖真实车辆和 CAN 收发器。
 *   这样你可以在只有 STM32F407 开发板 + USB 转串口的情况下学习完整链路：
 *
 *     模拟 CAN 帧 -> 队列 -> 报文解析 -> 车辆状态 -> 告警判断 -> 串口仪表盘
 *
 *   后续接真实 CAN 收发器时，只需要把 CAN_Sim_Task() 换成硬件 CAN 接收任务，
 *   继续使用 VehicleData_UpdateFromCanFrame() 即可，不需要改动数据模型和显示层。
 ******************************************************************************
 */

/* ===================== 功能开关 ===================== */

/*
 * 云端上报默认关闭。
 * 原因：云端上报需要填写真实 WiFi 名称、密码、华为云设备 ID 和设备密钥。
 * 初学阶段先跑通本地监控闭环；确认本地功能稳定后，再把此宏改为 1。
 */
#define VEHICLE_CLOUD_ENABLE        0    /* 云端开关：0=只跑本地监控，1=额外连 WiFi 上云 */

/* 串口仪表盘周期，单位 ms */
#define VEHICLE_DISPLAY_PERIOD_MS   1000  /* 每隔 1 秒往串口打印一次车辆状态表 */

/* 传感器采集周期，单位 ms */
#define VEHICLE_SENSOR_PERIOD_MS    2000  /* 每隔 2 秒读一次 ADC 和 DHT11 温湿度 */

/* CAN 模拟帧生成周期，单位 ms */
#define VEHICLE_CAN_SIM_PERIOD_MS   500   /* 每隔 0.5 秒造一批模拟 CAN 帧，喂给解析任务 */

/* 告警检测周期，单位 ms */
#define VEHICLE_ALARM_PERIOD_MS     1000  /* 每隔 1 秒检查一次有没有超速/高温等告警 */

/* 云端上报周期，单位 ms */
#define VEHICLE_CLOUD_PERIOD_MS     5000  /* 每隔 5 秒往云平台发一次数据（仅云端开启时有效） */


/* ===================== 告警阈值 ===================== */

/* 车速超过该值触发高速告警，单位 km/h */
#define VEHICLE_SPEED_WARN_KPH      120   /* 超速线：超过 120km/h 报 SPEED_HIGH */

/* 冷却液温度超过该值触发高温告警，单位 摄氏度 */
#define VEHICLE_COOLANT_WARN_C      95    /* 高温线：达到 95℃ 报 COOLANT_HIGH */

/* 电池电压低于该值触发低压告警，单位 mV */
#define VEHICLE_BATTERY_LOW_MV      11000 /* 亏电line：低于 11V 报 BATTERY_LOW */

/* 电量低于该值触发低电量告警，单位 % */
#define VEHICLE_SOC_LOW_PERCENT     20    /* 低电量线：低于 20% 报 SOC_LOW */


/* ===================== 可靠性与容错配置 ===================== */

/* 传感器连续失败达到该次数后判定为离线，触发降级（保留旧值，不再频繁重试） */
#define VEHICLE_SENSOR_FAIL_OFFLINE_THRESHOLD   3       /* 连续读失败 3 次 = 传感器离线 */

/* 传感器读取重试次数：偶发失败时先重试，避免一次干扰就报故障 */
#define VEHICLE_SENSOR_READ_RETRY               2       /* 读失败时最多再试 2 次，共 3 次机会 */

/* ADC 转换等待 EOC 的循环超时上限：防止 ADC 异常时无限死等卡死任务 */
#define VEHICLE_ADC_EOC_TIMEOUT                 100000UL/* 等 ADC 转换最多空转 10 万次，超时就放弃 */

/* 数据陈旧阈值（ms）：超过该时间未收到 CAN 帧或未成功读传感器，触发 DATA_STALE 告警 */
#define VEHICLE_CAN_STALE_MS                    3000    /* CAN 数据 3 秒没更新 = 数据陈旧 */
#define VEHICLE_SENSOR_STALE_MS                 8000    /* 传感器 8 秒没更新 = 数据陈旧 */

/* 独立看门狗溢出时间（ms）：由健康任务定期喂狗，任何关键任务卡死都会导致系统复位 */
#define VEHICLE_WATCHDOG_TIMEOUT_MS             3000    /* 看门狗 3 秒没人喂就复位整个系统 */
/* 健康任务喂狗周期（ms），必须小于看门狗溢出时间 */
#define VEHICLE_WATCHDOG_FEED_MS                500     /* 健康任务每 0.5 秒检查一次并喂狗 */
/* 任务心跳超时（ms）：关键任务超过该时间未上报心跳，健康任务停止喂狗触发复位 */
#define VEHICLE_TASK_HEARTBEAT_TIMEOUT_MS       5000    /* 某任务 5 秒不报平安就判定它卡死 */


/* ===================== CAN 模拟帧 ID ===================== */

/*
 * 这里定义的是学习用私有协议 ID，不是某个真实车型的原厂协议。
 * 真实车辆 CAN 报文需要依据车型 DBC 文件或厂家文档解析。
 */
#define VEHICLE_CAN_ID_speed        0x101   /* 帧 ID 0x101：这一帧装车速和转速 */
#define VEHICLE_CAN_ID_POWER        0x102   /* 帧 ID 0x102：这一帧装冷却液温度/电池电压/电量 */
#define VEHICLE_CAN_ID_STATUS       0x103   /* 帧 ID 0x103：这一帧装故障码 */


/* ===================== 任务栈大小 ===================== */

/*
 * FreeRTOS 中 xTaskCreate 的栈深度单位是 word，不是 byte。
 * 注意：sprintf 是栈消耗大户（ARMCC 下常需数百字节），
 * 调用 sprintf 的任务栈必须留足余量，否则开启栈溢出检测后会触发复位。
 * v1.2.1 起统一加大，避免"看起来能跑但一开检测就复位"的隐性故障。
 */
#define VEHICLE_STACK_CAN_SIM       512   /* 造帧任务栈：512 个 word */
#define VEHICLE_STACK_CAN_PARSE     512   /* 解析任务栈：512 个 word */
#define VEHICLE_STACK_SENSOR        768   /* 传感器任务栈：用了 sprintf+DHT11，栈需求最大 */
#define VEHICLE_STACK_ALARM         512   /* 告警任务栈：512 个 word */
#define VEHICLE_STACK_DISPLAY       1024  /* 显示任务栈：多处 sprintf 格式化，给到 1024 */
#define VEHICLE_STACK_CLOUD         768   /* 云端任务栈：768 个 word */
#define VEHICLE_STACK_WATCHDOG      512   /* 看门狗监控任务栈：512 个 word */


/* ===================== 诊断模式 ===================== */

/*
 * 诊断模式：定位启动/复位问题时临时设为 1。
 *   1 = 不开启硬件看门狗、故障钩子不自动复位（停机并保留串口输出，便于抓日志）；
 *   0 = 商业可靠性模式（看门狗 + 故障自动复位，正常交付使用）。
 * 注意：诊断模式只用于排查，最终交付必须为 0。
 */
#define VEHICLE_DIAGNOSTIC_MODE     0    /* 0=正常交付(故障自动复位)，1=调试模式(停机保现场) */


/* ===================== 任务优先级 ===================== */

/*
 * 数值越大优先级越高。
 * 云端任务优先级最低，避免网络阻塞影响本地监控。
 */
#define VEHICLE_PRIO_CAN_SIM        3    /* 造帧任务优先级 3 */
#define VEHICLE_PRIO_CAN_PARSE      3    /* 解析任务优先级 3（和造帧同级） */
#define VEHICLE_PRIO_SENSOR         2    /* 传感器任务优先级 2 */
#define VEHICLE_PRIO_ALARM          2    /* 告警任务优先级 2 */
#define VEHICLE_PRIO_DISPLAY        1    /* 显示任务优先级 1（最低之一，慢点无所谓） */
#define VEHICLE_PRIO_CLOUD          1    /* 云端任务优先级 1（网络阻塞不能拖垮本地） */
/* 看门狗监控任务用最高优先级：即使其他任务卡死，它也必须能按时运行喂狗/停狗 */
#define VEHICLE_PRIO_WATCHDOG       4    /* 看门狗任务优先级 4（最高，保命用） */

#endif
