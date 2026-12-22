#ifndef __VEHICLE_DATA_H
#define __VEHICLE_DATA_H

#include "stm32f4xx.h"
#include <stdbool.h>
#include "vehicle_types.h"

/**
 ******************************************************************************
 * @file    vehicle_data.h
 * @brief   车辆数据模型、CAN 报文解析、告警判断接口
 ******************************************************************************
 */

#define VEHICLE_ALARM_LOG_SIZE  16  // 告警日志本能记多少条，写满一圈后从头覆盖最老的

/**
 * @brief 初始化车辆数据模块
 * @return true=成功，false=互斥锁创建失败
 */
bool VehicleData_Init(void);

/**
 * @brief 用 CAN 帧更新车辆状态
 * @param frame: CAN 帧指针
 * @note 该函数会被 CAN 解析任务调用，内部使用互斥锁保护全局数据。
 */
void VehicleData_UpdateFromCanFrame(const VehicleCanFrame_t *frame);

/**
 * @brief 更新 ADC 原始值
 */
void VehicleData_UpdateAdcRaw(uint16_t adc_raw);

/**
 * @brief 更新车内温湿度
 * @param temp/humi: 温湿度值
 * @param valid: 本次读取是否有效（校验失败应传 false）
 * @note 内部维护连续失败计数与离线标志：连续失败超过阈值后标记离线，
 *       成功一次即清零并恢复在线。读取失败时保留上一次的有效值，
 *       避免界面数值剧烈跳变。
 */
void VehicleData_UpdateCabin(uint8_t temp, uint8_t humi, bool valid);

/**
 * @brief 读取车辆状态快照
 */
void VehicleData_GetSnapshot(VehicleData_t *snapshot);  // snapshot 是"输出口"：调用者准备一个空盒子，函数把车辆状态拷进去

/**
 * @brief 根据当前车辆状态计算告警
 * @return 当前告警位图
 */
uint8_t VehicleData_CheckAlarms(void);

/**
 * @brief 把告警位图转换成字符串
 */
void VehicleData_AlarmToString(uint8_t alarm_mask, char *buf, uint16_t buf_size);  // 把告警位图翻译成"超速|高温"这样的文字，写进 buf 交给调用者

/**
 * @brief 读取最近一条告警日志
 * @param index: 日志下标，0 表示最新
 * @param log: 输出日志项
 * @return true=读取成功，false=没有日志或下标越界
 */
bool VehicleData_GetAlarmLog(uint8_t index, VehicleAlarmLog_t *log);  // index=0 取最新一条日志，取到的内容通过 log 这个"输出口"带回去

/**
 * @brief 清空告警日志
 */
void VehicleData_ClearAlarmLog(void);

/**
 * @brief 读取传感器健康信息（连续失败次数、离线标志、最近成功时间戳）
 */
void VehicleData_GetSensorHealth(uint8_t *consecutive_fail,  // 输出口1：连续失败次数写进调用者给的地址
                                 bool *offline,             // 输出口2：离线标志写进这里
                                 uint32_t *last_ok_tick);   // 输出口3：最近一次成功读取的时间写进这里（不想要就传 NULL）

#endif
