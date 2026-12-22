#ifndef	_MQTT_H
#define	_MQTT_H

#include "stm32f4xx.h"
#include "uart.h"
#include "delay.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>



/**
 ******************************************************************************
 * @file    mqtt.h
 * @brief   MQTT 连接凭据与报文辅助宏
 * @warning 上传公开仓库前，请务必把下面的 CLIENT/USERNAME/PASSWD/TOPIC
 *          替换为自己的占位符（如 "YOUR_DEVICE_ID"），切勿泄露真实设备密钥！
 ******************************************************************************
 */

// 客户端id、用户名、密码（华为云 IoTDA 设备三元组）
// 使用前请把下面的占位符替换成你自己设备的真实值，再重新编译烧录。
// CLIENT: 客户端ID，格式 = 设备ID_0_0_时间戳（时间戳改成你生成密钥时的时间）
#define CLIENT	  "YOUR_DEVICE_ID_0_0_2026010100"
// USERNAME: 用户名，即设备ID
#define USERNAME  "YOUR_DEVICE_ID"
// PASSWD: 密码，即设备密钥（敏感信息！不要提交到公开仓库）
#define PASSWD	  "YOUR_DEVICE_SECRET"
// TOPIC: 属性上报主题，格式 = $oc/devices/设备ID/sys/properties/report
#define TOPIC	  "$oc/devices/YOUR_DEVICE_ID/sys/properties/report"

// 取 uint32_t 变量的低字节/次低字节：MQTT 报文字段长度用 2 字节大端表示
// BYTE1 是高字节，BYTE0 是低字节
#define BYTE0(X) (*((char *)&X + 0))
#define BYTE1(X) (*((char *)&X + 1))


#endif
