#ifndef _DHT11_H
#define _DHT11_H

#include "stm32f4xx.h"
#include "delay.h"
#include "uart.h"
#include <stdbool.h>

/* DHT11 读取结果：把"成功/无响应/校验失败"区分开，
 * 避免旧版把错误数据位 0 当成正常数据写入状态快照。 */
typedef enum
{
    DHT11_OK = 0,          /* 读取成功且校验通过 */
    DHT11_ERR_NO_RESPONSE, /* 传感器无应答（未接/断线/超时） */
    DHT11_ERR_CHECKSUM     /* 读到数据但校验和不一致（干扰/半字节） */
} DHT11_Result_t;

/**
 * @brief 读取温湿度（内部已含超时保护与校验和验证）
 * @param temp: 输出温度
 * @param humi: 输出湿度
 * @return DHT11_Result_t 结果码
 */
DHT11_Result_t DHT11_ReadData(uint8_t *temp, uint8_t *humi);

#endif
