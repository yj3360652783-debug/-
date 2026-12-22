#ifndef __VEHICLE_TYPES_H
#define __VEHICLE_TYPES_H

#include "stm32f4xx.h"
#include <stdbool.h>

/**
 ******************************************************************************
 * @file    vehicle_types.h
 * @brief   车载监控终端的数据类型定义
 ******************************************************************************
 */

/* ===================== 告警位定义 ===================== */

/* 每一个告警占用一个 bit，支持用 uint8_t 同时表示多个告警 */
/* 就像8个小开关排成一排：哪个告警发生就把对应开关拨到1，一个字节能同时记住多种告警 */
#define VEHICLE_ALARM_NONE          0x00  // 一个告警都没有，8 个开关全是关（二进制 0000 0000）
#define VEHICLE_ALARM_SPEED_HIGH    0x01  // 超速告警，占第 0 个开关（二进制 ...0000 0001）
#define VEHICLE_ALARM_COOLANT_HIGH  0x02  // 冷却液温度过高告警，占第 1 个开关（...0000 0010）
#define VEHICLE_ALARM_BATTERY_LOW   0x04  // 电池电压过低告警，占第 2 个开关（...0000 0100）
#define VEHICLE_ALARM_SOC_LOW       0x08  // 电量过低告警，占第 3 个开关（...0000 1000）
#define VEHICLE_ALARM_FAULT_CODE    0x10  // 收到故障码告警，占第 4 个开关（...0001 0000）
#define VEHICLE_ALARM_SENSOR_ERROR  0x20  // 传感器故障/离线告警，占第 5 个开关（...0010 0000）
#define VEHICLE_ALARM_DATA_STALE    0x40   /* 数据陈旧：CAN 或传感器长时间未更新 */  // 数据太久没刷新告警，占第 6 个开关（...0100 0000）


/**
 * @brief 学习用 CAN 帧结构
 * @note  真实 CAN 控制器接收后也可以整理成这个结构，统一交给解析层处理。
 */
typedef struct
{
    uint32_t id;       /* CAN 标准帧 ID */  // 这条报文的"身份证号"，靠它分辨装的是车速、电压还是故障码
    uint8_t  dlc;      /* 数据长度，最大 8 */  // 告诉我们 data 数组里有几个字节是有效的（CAN 一帧最多 8 字节）
    uint8_t  data[8];  /* 数据场 */  // 真正装数据的"小篮子"，最多 8 个字节，每个字节的含义由 id 决定
    uint32_t tick_ms;  /* FreeRTOS 时间戳，单位 ms */  // 记录这帧是"什么时候"收到的，用来判断数据是不是过期了
} VehicleCanFrame_t;


/**
 * @brief 车辆状态快照
 * @note  所有任务通过互斥锁读取该结构的快照，避免读写竞争。
 */
typedef struct
{
    uint32_t timestamp_ms;    /* 最近一次 CAN 数据更新时间 */  // CAN 数据的"保鲜时间"，太久没更新就说明数据可能过期了

    uint16_t speed_kph;       /* 车速，单位 km/h */  // 当前车速，就是仪表盘上显示的数字
    uint16_t rpm;             /* 发动机转速，单位 rpm */  // 发动机每分钟转多少圈
    int8_t   coolant_temp;    /* 冷却液温度，单位 摄氏度 */  // 防冻液温度，用带符号类型是因为可能是零下
    uint16_t battery_mv;      /* 电池电压，单位 mV */  // 电池电压，用毫伏表示，比如 12600 就是 12.6 伏
    uint8_t  soc;             /* 电量百分比，0~100 */  // 还剩多少电，相当于手机上的电量百分比

    uint8_t  cabin_temp;      /* 车内温度，单位 摄氏度 */  // 车厢里的温度
    uint8_t  cabin_humi;      /* 车内湿度，单位 % */  // 车厢里的相对湿度
    uint16_t adc_raw;         /* PA0 ADC 原始值，0~4095，可扩展为踏板/光照等输入 */  // 模数转换器读到的原始数字，12 位 ADC 所以最大是 4095

    uint8_t  fault_code;      /* 故障码，学习用简化字段 */  // 设备报的故障编号，0 表示没故障
    uint8_t  alarm_mask;      /* 当前告警位图 */  // 把多个告警"打包"进一个字节，每个 bit 代表一种告警

    uint32_t can_frame_count; /* 累计解析成功 CAN 帧数量 */  // 成功解析了多少帧，用来统计通信是否正常
    uint32_t can_error_count; /* 累计异常 CAN 帧数量 */  // 收到过多少坏帧（太短、ID 不认识等）
    uint32_t sensor_error_count; /* 累计传感器读取失败次数 */  // 传感器一共读失败了多少次，只增不减

    /* ===== 可靠性字段：用于失败降级与数据新鲜度判断 ===== */
    uint32_t sensor_timestamp_ms;      /* 最近一次传感器成功读取的时间戳 */  // 传感器数据的"保鲜时间"，用来判断传感器数据是否过期
    uint8_t  sensor_consecutive_fail;  /* 传感器连续失败次数（成功即清零） */  // 连着失败了多少次；成功一次就归零，和上面那个累计值不同
    bool     sensor_offline;           /* 连续失败超阈值后标记为离线 */  // 传感器是不是"掉线"了，true 表示离线
} VehicleData_t;


/**
 * @brief 告警日志记录项
 */
typedef struct
{
    uint32_t tick_ms;       // 这条日志发生的时间（系统 tick），记下"什么时候"报的警
    uint8_t  alarm_mask;    // 当时的告警位图，记录"那一刻"同时有哪些告警
} VehicleAlarmLog_t;

#endif
