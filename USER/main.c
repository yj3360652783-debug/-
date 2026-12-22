/**
 ******************************************************************************
 * @file    main.c
 * @project 基于 FreeRTOS 的车载数据监控终端
 * @version 1.2.2
 * @date    2026-12-18
 *
 * @brief
 *   默认链路：
 *     软件模拟 CAN 帧 -> FreeRTOS 队列 -> CAN 帧解析 -> 车辆状态快照
 *       -> 告警判断 -> 串口仪表盘输出
 *
 *   可选链路：
 *     车辆状态快照 -> 手写 MQTT 客户端 -> ESP8266 -> 华为云 IoTDA
 *
 * @hardware
 *   - MCU      : STM32F407ZET6 (Cortex-M4 @ 168MHz)
 *   - 调试串口 : USART1，PA9/PA10，115200bps
 *   - WiFi     : ESP8266，USART3，PB10/PB11，115200bps（云端功能默认关闭）
 *   - ADC      : PA0，用作“车辆辅助模拟量输入”
 *   - 温湿度   : DHT11，PB9，用作“车内环境模拟量”
 *
 * @important
 *   1. 真实 CAN 接线涉及车辆安全，未经许可不要接入真实车辆总线；
 *   2. 云端功能默认关闭，填写真实凭据后请确认不会提交到公开仓库。
 ******************************************************************************
 */

#include "stm32f4xx.h"
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "queue.h"

#include "adc.h"
#include "uart.h"
#include "delay.h"
#include "DHT11.h"
#include "mqtt.h"

#include "vehicle_config.h"
#include "vehicle_types.h"
#include "vehicle_data.h"
#include "can_sim.h"
#include "watchdog.h"
#include "version.h"


/* ===================== 宏定义 ===================== */

#define MS_TO_TICKS(ms)     ((TickType_t)((ms) * configTICK_RATE_HZ / 1000U))  // 把"毫秒"换算成 FreeRTOS 认识的"节拍数"


/* ===================== 全局缓冲区 ===================== */

/* MQTT 发送缓冲区：组装完成后交给 USART3 发送 */
static uint8_t sendbuf[1024];              // 装"要发给云端的 MQTT 报文"的大纸箱
static uint32_t sendcont = 0;              // 计数器：纸箱里已经装了多少字节

/* ESP8266 接收缓冲区：USART3 中断写入，MQTT 任务读取 */
static uint8_t revbuf[512];                // 装"ESP8266 回话"的收件箱
static volatile uint32_t revcnt = 0;       // 计数器：收件箱里已有多少字节（volatile=中断会改它，别优化掉）

/* 保护 sendbuf/revbuf 的互斥锁 */
static SemaphoreHandle_t xBufMutex = NULL; // 缓冲区的"钥匙"：同一时刻只让一个任务改缓冲区


/* ===================== 中断服务函数 ===================== */

/**
 * @brief USART3 接收中断
 * @note 增加边界检查，防止 ESP8266 连续输出时 revbuf 越界。
 */
void USART3_IRQHandler(void)
{
    /* 串口来新字节了才收，没来就啥也不干 */
    if (USART_GetITStatus(USART3, USART_IT_RXNE) != RESET)
    {
        uint8_t data = (uint8_t)USART_ReceiveData(USART3);  // 从串口读到的这一个字节，先临时放这里

        /* 收件箱还有空位就存进去，并补上字符串结尾 */
        if (revcnt < (sizeof(revbuf) - 1))
        {
            revbuf[revcnt++] = data;   // 把字节放进收件箱，计数器加一
            revbuf[revcnt] = '\0';     // 补个结束符，方便当字符串用
        }
        else
        {
            /* 缓冲区满时丢弃最新字节，等待任务层清空缓冲区 */
            revcnt = sizeof(revbuf) - 1;
        }
    }
}


/* ===================== 缓冲区辅助函数 ===================== */

/**
 * @brief 在临界区中清空 ESP8266 接收缓冲区
 */
static void ClearRxBuffer(void)
{
    taskENTER_CRITICAL();                        // 开始原子操作
    memset((char *)revbuf, 0, sizeof(revbuf));   // 清空接收缓冲区
    revcnt = 0;                                  // 计数器归零
    taskEXIT_CRITICAL();                         // 退出原子操作
}


/**
 * @brief 在互斥锁保护下清空 MQTT 发送缓冲区
 */
static void ClearTxBuffer(void)
{
    xSemaphoreTake(xBufMutex, portMAX_DELAY);    // 加互斥锁
    memset((char *)sendbuf, 0, sizeof(sendbuf)); // 清空发送缓冲区
    sendcont = 0;                                // 计数器归零
    xSemaphoreGive(xBufMutex);                   // 解互斥锁
}


/* ===================== FreeRTOS 健壮性回调函数 ===================== */

/**
 * @brief 栈溢出回调函数
 * @note 开启 configCHECK_FOR_STACK_OVERFLOW 后，某任务栈溢出会被调用。
 *       这里打印任务名并主动系统复位，避免带着被破坏的栈继续跑飞。
 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;                                 // 这个参数没用到，写上是为了消除"未使用"警告
    USART1_SendString("FATAL: stack overflow in task: ");
    /* 有任务名就把它打印出来，好定位是哪个任务的栈爆了 */
    if (pcTaskName != NULL)
    {
        USART1_SendString(pcTaskName);
    }
/* 诊断模式：停机保留现场；正式模式：直接重启 */
#if VEHICLE_DIAGNOSTIC_MODE
    USART1_SendString("\r\nDIAG: auto reset disabled, halted here\r\n");
    taskDISABLE_INTERRUPTS();                     // 关掉所有中断，别让它继续乱跑
    for (;;);   /* 诊断模式：停机，保留现场，方便抓取串口定位 */
#else
    USART1_SendString("\r\nSystem reset...\r\n");
    taskDISABLE_INTERRUPTS();                     // 先关中断，安安静静地去复位
    NVIC_SystemReset();                           // 让芯片整个重启，从头再来
#endif
}

/**
 * @brief 内存分配失败回调函数（75KB的静态堆）
 * @note 堆耗尽时调用，打印错误并复位，避免 xTaskCreate/xQueueCreate 静默失败
 *       导致系统进入半初始化状态。
 */
void vApplicationMallocFailedHook(void)
{
    USART1_SendString("FATAL: malloc failed (heap exhausted)\r\n");
/* 同样是：诊断模式停机，正式模式重启 */
#if VEHICLE_DIAGNOSTIC_MODE
    USART1_SendString("DIAG: auto reset disabled, halted here\r\n");
    taskDISABLE_INTERRUPTS();                     // 关中断，停机
    for (;;);   /* 诊断模式：停在这里保留现场 */
#else
    USART1_SendString("System reset...\r\n");
    taskDISABLE_INTERRUPTS();                     // 关中断，准备复位
    NVIC_SystemReset();                           // 重启芯片
#endif
}


/* ===================== 任务函数 ===================== */

/**
 * @brief CAN 帧解析任务
 *
 * 从模拟 CAN 队列取帧，交给数据层解析。
 * 如果以后替换为真实 CAN 控制器，只需把队列数据源换成 CAN 接收中断即可。
 */
static void CANParse_Task(void *arg)
{
    VehicleCanFrame_t frame;                          // 用来装"取出来的一帧 CAN 数据"的临时盒子
    QueueHandle_t queue = (QueueHandle_t)CANSim_GetQueueHandle();  // 拿到队列的句柄（传送带编号）

    (void)arg;                                        // 参数没用到，写上消除"未使用"警告

    /* 任务主循环：上电后一直循环干活，永不返回 */
    while (1)
    {
        /*
         * 关键：用带超时的等待，而不是 portMAX_DELAY 无限阻塞。
         * 原因：换成真实 CAN 后，车辆静止时总线可能长时间无报文。
         * 若无限阻塞，本任务无法上报心跳，看门狗会误判"任务卡死"而复位系统。
         * 现在每次超时都会喂一次心跳，把"任务活着"和"暂时没数据"分开：
         *   - 任务卡死 → 心跳停止 → 看门狗复位；
         *   - 只是没数据 → 任务仍喂心跳，由 DATA_STALE 告警负责提示。
         */
        if (queue != NULL && xQueueReceive(queue, &frame, MS_TO_TICKS(1000)) == pdTRUE)
        {
            VehicleData_UpdateFromCanFrame(&frame);   // 把这一帧交给数据层去翻译成车辆状态
        }

        /* 无论是否收到帧，都上报心跳，证明本任务仍在工作 */
        Watchdog_Beat(WD_BIT_CAN_PARSE);              // 向看门狗报个到：我还活着
    }
}


/**
 * @brief 传感器采集任务
 *
 * 本工程把 ADC 和 DHT11 看作“车内辅助量”：
 *   - PA0 ADC：可扩展为踏板开度、电池检测输入或光照输入；
 *   - DHT11  ：车厢温湿度模拟量。
 */
static void Sensor_Task(void *arg)
{
    uint8_t temp = 0;                                  // 装 DHT11 读到的温度（整数摄氏度）
    uint8_t humi = 0;                                  // 装 DHT11 读到的湿度（整数百分比）
    uint16_t adc_value = 0;                            // 装 ADC 转换出来的数字量（0~4095）
    uint32_t adc_timeout = 0;                          // 计数器：ADC 等结果等了多久，防止死等
    DHT11_Result_t dht_result = DHT11_ERR_NO_RESPONSE; // 记"这次温湿度读成功还是失败"的结果
    bool dht_ok = false;                               // 开关：这次温湿度到底成没成功（true=成功）
    int retry = 0;                                     // 计数器：温湿度已经重试了几次
    char msg[160];                                     // 临时拼装要打印的串口文字

    (void)arg;                                         // 参数没用到，消除"未使用"警告

    /* 任务主循环：每隔一小段时间采一轮传感器 */
    while (1)
    {
        /*
         * ADC 采集：原实现是 while(EOC==RESET){} 无限死等，
         * ADC 一旦异常会让整个传感器任务永久卡死。这里改为带超时上限。
         */
        adc_timeout = 0;                               // 每轮开始把超时计数器清零
        ADC_SoftwareStartConv(ADC1);                   // 通知 ADC：开始转换
        /* 等 ADC 转换完成，但最多等这么久，绝不无限死等 */
        while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
        {
            if (++adc_timeout > VEHICLE_ADC_EOC_TIMEOUT)
            {
                break;  /* 超时退出，使用上一次的值，绝不死等 */
            }
        }

        /* 这次真的转换完成了，才去取新值 */
        if (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) != RESET)
        {
            adc_value = ADC_GetConversionValue(ADC1);  // 把 ADC 算好的数字取回来
            VehicleData_UpdateAdcRaw(adc_value);       // 交给数据层记下来
        }

        /*
         * DHT11 采集：偶发干扰导致一次失败很常见，
         * 先重试 VEHICLE_SENSOR_READ_RETRY 次，仍失败才上报失败。
         */
        dht_result = DHT11_ERR_NO_RESPONSE;            // 先当成"没响应"，等下重试
        /* 读失败就重试几次，成功就提前跳出 */
        for (retry = 0; retry <= VEHICLE_SENSOR_READ_RETRY; retry++)
        {
            dht_result = DHT11_ReadData(&temp, &humi); // 读一次温湿度，结果放进 temp/humi
            if (dht_result == DHT11_OK)
            {
                break;  /* 本次读取成功，无需继续重试 */
            }
        }

        dht_ok = (dht_result == DHT11_OK);             // 把"读成功没"记成 true/false
        VehicleData_UpdateCabin(temp, humi, dht_ok);   // 把车厢温湿度交给数据层记下来

        /* 把本轮结果拼成一行文字，准备从串口打印 */
        sprintf(msg, "SENSOR: adc=%u, dht=%s(%d), temp=%u, humi=%u\r\n",
                (unsigned int)adc_value,
                dht_ok ? "OK" : "FAIL",
                (int)dht_result,
                (unsigned int)temp,
                (unsigned int)humi);
        USART1_SendString(msg);                        // 把这一行文字从串口发出去

        /* 上报心跳：证明本任务本轮完整执行完毕 */
        Watchdog_Beat(WD_BIT_SENSOR);                  // 向看门狗报个到

        vTaskDelay(MS_TO_TICKS(VEHICLE_SENSOR_PERIOD_MS)); // 休息一会儿，到点再采下一轮
    }
}


/**
 * @brief 告警检测任务
 *
 * 只有告警状态发生变化时才输出提示，避免串口被刷满。
 */
static void Alarm_Task(void *arg)
{
    uint8_t alarm_now = VEHICLE_ALARM_NONE;   // 当前告警状态（本轮刚查出来的）
    uint8_t alarm_last = VEHICLE_ALARM_NONE;  // 上一次的告警状态，用来比对"有没有变化"
    char alarm_text[128];                     // 把告警编号翻译成人话后放这里

    (void)arg;                                // 参数没用到，消除"未使用"警告

    /* 任务主循环：定时查一次有没有告警 */
    while (1)
    {
        alarm_now = VehicleData_CheckAlarms(); // 去数据层查当前有没有告警

        /* 只在告警状态发生变化时才打印，避免串口被刷屏 */
        if (alarm_now != alarm_last)
        {
            VehicleData_AlarmToString(alarm_now, alarm_text, sizeof(alarm_text)); // 把告警编号翻译成文字

            /* 从"有告警"变成"没告警"，报个平安 */
            if (alarm_now == VEHICLE_ALARM_NONE)
            {
                USART1_SendString("ALARM: cleared\r\n");
            }
            else
            {
                USART1_SendString("ALARM: ");
                USART1_SendString(alarm_text);
                USART1_SendString("\r\n");
            }

            alarm_last = alarm_now;           // 记下本轮状态，下轮好比对
        }

        Watchdog_Beat(WD_BIT_ALARM);          // 向看门狗报个到
        vTaskDelay(MS_TO_TICKS(VEHICLE_ALARM_PERIOD_MS)); // 休息一会儿再查
    }
}


/**
 * @brief 串口仪表盘任务
 *
 * 用 USART1 打印车辆状态，便于没有屏幕时也能验证工程运行状态。
 */
static void Display_Task(void *arg)
{
    VehicleData_t snap;            // 车辆状态快照：某一瞬间所有数据的"合影"
    char line[160];                // 临时拼装一行要打印的串口文字
    uint32_t queue_full = 0;       // 记"CAN 队列满导致丢帧"的次数
    uint8_t sensor_fail = 0;       // 传感器累计失败次数
    bool sensor_offline = false;   // 传感器是否离线（true=离线）
    uint32_t sensor_last_ok = 0;   // 传感器上一次成功读取的时间戳

    (void)arg;                     // 参数没用到，消除"未使用"警告

    /* 任务主循环：定时把车辆状态打印成一张"仪表盘" */
    while (1)
    {
        VehicleData_GetSnapshot(&snap); // 拍一张当前车辆状态的"快照"

        USART1_SendString("\r\n================ VEHICLE MONITOR ================\r\n");

        /* 第一行：车速、转速、水温 */
        sprintf(line,
                "SPEED=%4u km/h   RPM=%5u   COOLANT=%3d C\r\n",
                (unsigned int)snap.speed_kph,
                (unsigned int)snap.rpm,
                (int)snap.coolant_temp);
        USART1_SendString(line);

        /* 第二行：电压、电量、故障码 */
        sprintf(line,
                "BATTERY=%5u mV   SOC=%3u %%   FAULT=0x%02X\r\n",
                (unsigned int)snap.battery_mv,
                (unsigned int)snap.soc,
                (unsigned int)snap.fault_code);
        USART1_SendString(line);

        /* 第三行：车内温湿度、ADC 原始值 */
        sprintf(line,
                "CABIN_T=%3u C   CABIN_H=%3u %%   ADC=%4u\r\n",
                (unsigned int)snap.cabin_temp,
                (unsigned int)snap.cabin_humi,
                (unsigned int)snap.adc_raw);
        USART1_SendString(line);

        queue_full = CANSim_GetQueueFullCount(); // 取"队列满丢帧"的计数

        /* 第四行：收帧数、CAN 错误、队列满、传感器错误、时间戳 */
        sprintf(line,
                "FRAMES=%u   CAN_ERR=%u   QFULL=%u   SENSOR_ERR=%u   TICK=%u\r\n",
                (unsigned int)snap.can_frame_count,
                (unsigned int)snap.can_error_count,
                (unsigned int)queue_full,
                (unsigned int)snap.sensor_error_count,
                (unsigned int)snap.timestamp_ms);
        USART1_SendString(line);

        /* 传感器健康状态：把可靠性数据显式输出，便于验证失败降级逻辑 */
        VehicleData_GetSensorHealth(&sensor_fail, &sensor_offline, &sensor_last_ok); // 取传感器健康信息
        sprintf(line,
                "SENSOR_HEALTH: fail=%u, offline=%s, last_ok=%u\r\n",
                (unsigned int)sensor_fail,
                sensor_offline ? "YES" : "NO",
                (unsigned int)sensor_last_ok);
        USART1_SendString(line);

        Watchdog_Beat(WD_BIT_DISPLAY);            // 向看门狗报个到
        vTaskDelay(MS_TO_TICKS(VEHICLE_DISPLAY_PERIOD_MS)); // 休息一会儿再刷屏
    }
}


/* ===================== MQTT 云端上报（默认关闭） ===================== */

/**
 * @brief 建立 MQTT 连接
 * @return true=连接成功，false=连接失败
 */
static bool mqtt_connect(void)
{
    uint32_t wait_ms = 0;      // 计数器：等服务器回复等了多少毫秒
    uint32_t client_len = 0;   // 客户端 ID 的长度
    uint32_t username_len = 0; // 用户名长度
    uint32_t passwd_len = 0;   // 密码长度
    uint32_t remain_len = 0;   // MQTT 报文的"剩余长度"字段，先算出来好填进去
    uint32_t encoded = 0;      // 临时变量：把剩余长度按 MQTT 规则编成一个字节

    ClearTxBuffer();           // 发件纸箱先擦干净
    ClearRxBuffer();           // 收件箱子也擦干净

    client_len = strlen(CLIENT);       // 量一下客户端 ID 有多长
    username_len = strlen(USERNAME);   // 量一下用户名有多长
    passwd_len = strlen(PASSWD);       // 量一下密码有多长

    remain_len = 10 + 2 + client_len + 2 + username_len + 2 + passwd_len; // 算出"还要发多少字节"

    xSemaphoreTake(xBufMutex, portMAX_DELAY); // 拿钥匙，准备往发件纸箱里装报文

    sendbuf[sendcont++] = 0x10; // 报文类型 0x10 = CONNECT（我要握手了）

    /* 把剩余长度按 MQTT 规则编成 1~4 个字节：每满 128 就往前进一位 */
    do
    {
        encoded = remain_len % 128;    // 取低位 7 位
        remain_len /= 128;             // 高位留着下一轮
        if (remain_len > 0)
        {
            encoded |= 0x80;           // 还有后续字节，最高位标 1
        }
        sendbuf[sendcont++] = (uint8_t)encoded; // 把一个字节装进报文
    } while (remain_len > 0);

    sendbuf[sendcont++] = 0x00;   // 协议名长度高字节
    sendbuf[sendcont++] = 0x04;   // 协议名长度低字节 = 4
    sendbuf[sendcont++] = 'M';    // 协议名 "MQTT" 的四个字母
    sendbuf[sendcont++] = 'Q';
    sendbuf[sendcont++] = 'T';
    sendbuf[sendcont++] = 'T';
    sendbuf[sendcont++] = 0x04;   // 协议级别：MQTT 3.1.1
    sendbuf[sendcont++] = 0xC2;   // 连接标志：清理会话 + 需要用户名密码
    sendbuf[sendcont++] = 0x00;   // 保活时间高字节
    sendbuf[sendcont++] = 0x6E;   // 保活时间低字节：110 秒

    /* 客户端 ID：先写 2 字节长度，再写内容 */
    sendbuf[sendcont++] = BYTE1(client_len);
    sendbuf[sendcont++] = BYTE0(client_len);
    memcpy(&sendbuf[sendcont], CLIENT, client_len);
    sendcont += client_len;

    /* 用户名：同样先长度后内容 */
    sendbuf[sendcont++] = BYTE1(username_len);
    sendbuf[sendcont++] = BYTE0(username_len);
    memcpy(&sendbuf[sendcont], USERNAME, username_len);
    sendcont += username_len;

    /* 密码：同样先长度后内容 */
    sendbuf[sendcont++] = BYTE1(passwd_len);
    sendbuf[sendcont++] = BYTE0(passwd_len);
    memcpy(&sendbuf[sendcont], PASSWD, passwd_len);
    sendcont += passwd_len;

    USART3_SendByte((char *)sendbuf, sendcont); // 把整包报文通过 ESP8266 发出去
    xSemaphoreGive(xBufMutex);                  // 发完把钥匙还回去

    /* 最多等 3 秒，看服务器有没有回"连接成功"的答复 */
    while (wait_ms < 3000)
    {
        /* 收到 0x20 0x02 ... 0x00 这样的答复，就是连上了 */
        if (revcnt >= 4 &&
            revbuf[0] == 0x20 &&
            revbuf[1] == 0x02 &&
            revbuf[3] == 0x00)
        {
            USART1_SendString("MQTT: connected\r\n");
            return true;
        }

        vTaskDelay(1); // 等 1 个节拍再看看
        wait_ms++;     // 等待时间加一
    }

    USART1_SendString("MQTT: connect failed\r\n");
    return false;
}


/**
 * @brief 上报车辆状态
 */
static void mqtt_report_vehicle(void)
{
    VehicleData_t snap;      // 车辆状态快照
    uint8_t payload[256];    // 装要上报的 JSON 数据的"信封"
    uint32_t topic_len = 0;  // 主题名长度
    uint32_t payload_len = 0;// JSON 内容长度
    uint32_t remain_len = 0; // MQTT 报文的"剩余长度"字段
    uint32_t encoded = 0;    // 临时变量：把剩余长度编成一个字节

    VehicleData_GetSnapshot(&snap); // 先拍一张车辆状态快照

    /* 把车辆状态拼成一段 JSON（云端能看懂的格式） */
    sprintf((char *)payload,
            "{\"services\":[{\"service_id\":\"vehicle_monitor\","
            "\"properties\":{\"speed\":%u,\"rpm\":%u,\"coolant\":%d,"
            "\"battery\":%u,\"soc\":%u,\"fault\":%u,\"alarm\":%u}}]}",
            (unsigned int)snap.speed_kph,
            (unsigned int)snap.rpm,
            (int)snap.coolant_temp,
            (unsigned int)snap.battery_mv,
            (unsigned int)snap.soc,
            (unsigned int)snap.fault_code,
            (unsigned int)snap.alarm_mask);

    ClearTxBuffer(); // 发件纸箱擦干净
    ClearRxBuffer(); // 收件箱子擦干净

    topic_len = strlen(TOPIC);                 // 量一下主题名多长
    payload_len = strlen((char *)payload);     // 量一下 JSON 多长
    remain_len = 2 + topic_len + payload_len;  // 算出还要发多少字节

    xSemaphoreTake(xBufMutex, portMAX_DELAY);  // 拿钥匙，开始装报文

    sendbuf[sendcont++] = 0x30; // 报文类型 0x30 = PUBLISH（我要发数据了）

    /* 把剩余长度按 MQTT 规则编成 1~4 个字节 */
    do
    {
        encoded = remain_len % 128;
        remain_len /= 128;
        if (remain_len > 0)
        {
            encoded |= 0x80;
        }
        sendbuf[sendcont++] = (uint8_t)encoded;
    } while (remain_len > 0);

    /* 主题名：先写 2 字节长度，再写内容 */
    sendbuf[sendcont++] = BYTE1(topic_len);
    sendbuf[sendcont++] = BYTE0(topic_len);
    memcpy(&sendbuf[sendcont], TOPIC, topic_len);
    sendcont += topic_len;

    /* 紧接着放 JSON 数据内容 */
    memcpy(&sendbuf[sendcont], payload, payload_len);
    sendcont += payload_len;

    USART3_SendByte((char *)sendbuf, sendcont); // 整包发出去
    xSemaphoreGive(xBufMutex);                  // 还钥匙

    USART1_SendString("MQTT: vehicle data reported\r\n"); // 串口报一句"已上报"
}


/**
 * @brief 云端通信任务
 *
 * 只有当 vehicle_config.h 中 VEHICLE_CLOUD_ENABLE=1 时才会创建。
 */
static void Cloud_Task(void *arg)
{
    bool connected = false; // 开关：当前 MQTT 连上没有（false=没连，要先去连）

    (void)arg;              // 参数没用到，消除"未使用"警告

    /* 任务主循环：连上了就上报，掉线了就重连 */
    while (1)
    {
        /* 没连上就先走一遍配网 + 握手流程 */
        if (!connected)
        {
            /* 退出透传模式 */
            USART3_SendString("+++");
            vTaskDelay(MS_TO_TICKS(1000));

            USART3_SendString("AT+CWMODE=1\r\n"); // 让 ESP8266 工作在 Station（连别人 WiFi）模式
            vTaskDelay(MS_TO_TICKS(2000));
            ClearRxBuffer();

            /* 使用前请替换为你自己的 WiFi 信息 */
            USART3_SendString("AT+CWJAP=\"YOUR_WIFI_SSID\",\"YOUR_WIFI_PASSWORD\"\r\n"); // 连接 WiFi 的 AT 指令
            vTaskDelay(MS_TO_TICKS(3000));
            ClearRxBuffer();

            /* 使用前请替换为你自己的华为云 IoTDA 接入域名 */
            USART3_SendString("AT+CIPSTART=\"TCP\",\"YOUR_IOTDA_SERVER\",1883\r\n"); // 跟云服务器建立 TCP 连接
            vTaskDelay(MS_TO_TICKS(3000));
            ClearRxBuffer();

            USART3_SendString("AT+CIPMODE=1\r\n"); // 开启透传：后面发的东西都当数据原样送出去
            vTaskDelay(MS_TO_TICKS(2000));
            ClearRxBuffer();

            USART3_SendString("AT+CIPSEND\r\n");   // 进入发送模式，接下来直接发 MQTT 报文
            vTaskDelay(MS_TO_TICKS(2000));
            ClearRxBuffer();

            connected = mqtt_connect();            // 用 MQTT 协议跟服务器握手
            /* 连不上就歇 3 秒，下一轮再试 */
            if (!connected)
            {
                vTaskDelay(MS_TO_TICKS(3000));
                continue;
            }
        }

        mqtt_report_vehicle(); // 连上了就把车辆状态报给云端

        /* 简单心跳：等待 PINGRESP 判断连接是否仍然存活 */
        ClearTxBuffer();
        ClearRxBuffer();

        xSemaphoreTake(xBufMutex, portMAX_DELAY); // 拿钥匙，装心跳包
        sendbuf[sendcont++] = 0xC0;               // 报文类型 0xC0 = PINGREQ（你还活着吗）
        sendbuf[sendcont++] = 0x00;               // 心跳包没有内容，长度 0
        USART3_SendByte((char *)sendbuf, sendcont); // 发心跳包
        xSemaphoreGive(xBufMutex);                // 还钥匙

        vTaskDelay(MS_TO_TICKS(3000));

        /* 收到 0xD0 0x00 就是 PINGRESP，说明连接还活着 */
        if (revcnt >= 2 && revbuf[0] == 0xD0 && revbuf[1] == 0x00)
        {
            /* 连接正常 */
        }
        else
        {
            USART1_SendString("MQTT: heartbeat timeout, reconnect\r\n");
            connected = false; // 心跳超时，标记掉线，下轮重连
        }

        vTaskDelay(MS_TO_TICKS(VEHICLE_CLOUD_PERIOD_MS));
    }
}


/* ===================== 主函数 ===================== */

int main(void)
{
    BaseType_t ret = pdFAIL; // 装"任务创建结果"的返回值（pdPASS=成功）
    char line[128];          // 临时拼装一行开机打印信息

/* 根据配置决定开机信息里显示 CLOUD=ON 还是 OFF */
#if VEHICLE_CLOUD_ENABLE
    const char *cloud_state = "ON";  // 云端功能开了
#else
    const char *cloud_state = "OFF"; // 云端功能关了（默认）
#endif

    /* 初始化外设 */
    USART1_Config(115200); // 调试串口：打印信息用
    USART3_Config(115200); // 连 ESP8266 的串口
    ADC1_config();         // 初始化 ADC，准备采集模拟量

    USART1_SendString("\r\nVehicle Monitor Booting...\r\n");

    sprintf(line, "FIRMWARE: %s %s (build %s)\r\n", // 拼一行固件版本信息
            VEHICLE_FW_NAME, VEHICLE_FW_VERSION_STRING, VEHICLE_FW_BUILD_DATE);
    USART1_SendString(line);

    sprintf(line, "CONFIG: CLOUD=%s, CAN_SIM=%ums, DISPLAY=%ums, ALARM=%ums\r\n", // 拼一行当前配置
            cloud_state,
            (unsigned int)VEHICLE_CAN_SIM_PERIOD_MS,
            (unsigned int)VEHICLE_DISPLAY_PERIOD_MS,
            (unsigned int)VEHICLE_ALARM_PERIOD_MS);
    USART1_SendString(line);

    /* 创建互斥锁 */
    xBufMutex = xSemaphoreCreateMutex(); // 造一把保护缓冲区的"钥匙"
    /* 钥匙都造不出来，系统没法正常跑，只能停机 */
    if (xBufMutex == NULL)
    {
        USART1_SendString("FATAL: xBufMutex create failed\r\n");
        while (1); // 停在这里不动了
    }

    /* 初始化车辆数据模型和模拟 CAN 队列 */
    /* 数据模型初始化失败就没法继续，停机 */
    if (!VehicleData_Init())
    {
        USART1_SendString("FATAL: VehicleData_Init failed\r\n");
        while (1); // 停机
    }

    /* CAN 队列建不出来也停机 */
    if (!CANSim_CreateQueue())
    {
        USART1_SendString("FATAL: CAN queue create failed\r\n");
        while (1); // 停机
    }

    /* 初始化独立看门狗监控（注意：IWDG 一旦开启只能靠复位关闭） */
#if !VEHICLE_DIAGNOSTIC_MODE
    /* 看门狗没起来只打警告，不强行停机 */
    if (!Watchdog_Init())
    {
        USART1_SendString("WARN: watchdog init failed\r\n");
    }
#else
    USART1_SendString("DIAG: watchdog disabled (diagnostic mode)\r\n");
#endif

    /* 任务 1：模拟 CAN 数据源 */
    ret = xTaskCreate(CANSim_Task,           // 要跑的任务函数
                      "CAN_SIM",             // 任务名字，方便调试
                      VEHICLE_STACK_CAN_SIM, // 栈大小：给这个任务分多少内存
                      NULL,                  // 传给任务的参数，这里不需要
                      VEHICLE_PRIO_CAN_SIM,  // 优先级：数字越大越优先
                      NULL);                 // 任务句柄，这里用不到
    /* 某个任务没建起来就打警告，其余任务照常运行 */
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: CAN_SIM task create failed\r\n");
    }

    /* 任务 2：CAN 帧解析 */
    ret = xTaskCreate(CANParse_Task,
                      "CAN_PARSE",
                      VEHICLE_STACK_CAN_PARSE,
                      NULL,
                      VEHICLE_PRIO_CAN_PARSE,
                      NULL);
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: CAN_PARSE task create failed\r\n");
    }

    /* 任务 3：传感器采集 */
    ret = xTaskCreate(Sensor_Task,
                      "SENSOR",
                      VEHICLE_STACK_SENSOR,
                      NULL,
                      VEHICLE_PRIO_SENSOR,
                      NULL);
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: SENSOR task create failed\r\n");
    }

    /* 任务 4：告警检测 */
    ret = xTaskCreate(Alarm_Task,
                      "ALARM",
                      VEHICLE_STACK_ALARM,
                      NULL,
                      VEHICLE_PRIO_ALARM,
                      NULL);
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: ALARM task create failed\r\n");
    }

    /* 任务 5：串口仪表盘 */
    ret = xTaskCreate(Display_Task,
                      "DISPLAY",
                      VEHICLE_STACK_DISPLAY,
                      NULL,
                      VEHICLE_PRIO_DISPLAY,
                      NULL);
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: DISPLAY task create failed\r\n");
    }

    /* 任务 6：看门狗健康监控（最高优先级，负责检查心跳并喂狗） */
#if !VEHICLE_DIAGNOSTIC_MODE
    ret = xTaskCreate(Watchdog_MonitorTask,
                      "WD_MONITOR",
                      VEHICLE_STACK_WATCHDOG,
                      NULL,
                      VEHICLE_PRIO_WATCHDOG,
                      NULL);
    if (ret != pdPASS)
    {
        /* 监控任务创建失败很严重：没有它 IWDG 会溢出复位，这里明确报错 */
        USART1_SendString("FATAL: watchdog monitor task create failed\r\n");
    }
#else
    /* 诊断模式：不开狗也不创建喂狗任务，避免"开了不喂"导致立即复位 */
    (void)Watchdog_MonitorTask;
#endif

/* 云端任务默认不创建，避免没有配置 WiFi 时反复打印连接失败 */
#if VEHICLE_CLOUD_ENABLE
    ret = xTaskCreate(Cloud_Task,
                      "CLOUD",
                      VEHICLE_STACK_CLOUD,
                      NULL,
                      VEHICLE_PRIO_CLOUD,
                      NULL);
    if (ret != pdPASS)
    {
        USART1_SendString("WARN: CLOUD task create failed\r\n");
    }
#else
    /* 仅用于消除“函数已定义但未引用”的编译警告，不改变运行行为 */
    (void)Cloud_Task;
#endif

    /* 启动自检：打印剩余堆，用于判断任务/栈是否创建成功、堆是否耗尽 */
    sprintf(line, "BOOT CHECK: heap free=%u bytes, diag=%s\r\n", // 拼一行开机自检信息
            (unsigned int)xPortGetFreeHeapSize(),
#if VEHICLE_DIAGNOSTIC_MODE
            "ON");
#else
            "OFF");
#endif
    USART1_SendString(line);

    USART1_SendString("Vehicle Monitor Started\r\n");

    vTaskStartScheduler(); // 启动调度器：从这一刻起 FreeRTOS 接管，各任务开始跑

    /* 正常情况下不会执行到这里 */
    while (1); // 真跑到这里，说明调度器没起来
}
