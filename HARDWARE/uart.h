/**
 ******************************************************************************
 * @file    uart.h
 * @brief   串口驱动对外接口（USART1/2/3）
 *
 * @note 引脚分配：
 *         USART1  TX-PA9 / RX-PA10  → USB 转 TTL，连接电脑串口助手（调试输出）
 *         USART2  TX-PA2 / RX-PA3   → 蓝牙模块
 *         USART3  TX-PB10 / RX-PB11 → ESP8266 WiFi 模块（MQTT 云端上报）
 ******************************************************************************
 */

#ifndef _UART_H
#define _UART_H

#include "stm32f4xx.h"

/* ---- 初始化函数（参数为波特率，如 115200）---- */
void USART1_Config(uint32_t Baud);   /* 初始化 USART1，同时开启接收中断 */
void USART2_Config(uint32_t Baud);   /* 初始化 USART2，同时开启接收中断 */
void USART3_Config(uint32_t Baud);   /* 初始化 USART3，同时开启接收中断 */

/* ---- 发送函数 ---- */
void USART1_SendString(char *string);             /* 发字符串到电脑串口（遇 '\0' 结束） */
void USART3_SendString(char *string);             /* 发字符串到 ESP8266，用于 AT 指令 */
void USART3_SendByte(char *string, uint32_t len); /* 发指定长度数据到 ESP8266，用于 MQTT 二进制报文 */

#endif
