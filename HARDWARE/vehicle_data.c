/**
 ******************************************************************************
 * @file    vehicle_data.c
 * @brief   车辆数据模型、CAN 报文解析、告警判断实现
 *
 * @note
 *   本文件是工程的“数据层”。它不关心数据来自真实 CAN、模拟 CAN 还是其他来源，
 *   只负责把合法 CAN 帧转换成统一的 VehicleData_t 状态快照，并计算告警。
 *
 *   后续接真实 CAN 硬件时，建议只替换 can_sim.c，不要改本文件。
 ******************************************************************************
 */

#include "stm32f4xx.h"
#include <stdio.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "vehicle_config.h"
#include "vehicle_types.h"
#include "vehicle_data.h"


/* ===================== 内部静态变量 ===================== */

/* 全局车辆状态：所有任务只能通过互斥锁访问 */
static VehicleData_t s_vehicle = {0};  // 全工程唯一的"车辆状态档案本"，所有任务都来读，但要改必须先拿锁

/* 保护 s_vehicle 的互斥锁 */
static SemaphoreHandle_t s_dataMutex = NULL;  // 保护档案本的"门禁卡"，同一时刻只允许一个任务进去读写，防止抢着改把数据改乱

/* 告警日志环形缓冲区 */
static VehicleAlarmLog_t s_alarmLog[VEHICLE_ALARM_LOG_SIZE];  // 告警日志本，像环形跑道一样写满一圈又从头写
static uint8_t s_alarmLogWrite = 0;  // "下一条写到哪一格"的页码，写满会绕回 0
static uint8_t s_alarmLogCount = 0;  // 目前本子里已经记了多少条日志


/* ===================== 小工具函数 ===================== */

/**
 * @brief 安全拼接告警字符串
 */
static void AlarmStringAppend(char *buf, uint16_t buf_size, const char *text)
{
    uint16_t used = 0;  // 已经往 buf 里写了多少个字符（当前字符串长度）
    uint16_t i = 0;     // 遍历 text 时的下标

    if (buf == NULL || text == NULL || buf_size == 0)
    {
        return;  // 传进来的指针是空的、或缓冲区大小为 0，直接返回，防止程序访问非法内存崩溃
    }

    /* 从头数一遍 buf，找到已有内容的末尾（C 字符串以 '\0' 结尾） */
    while (used < buf_size && buf[used] != '\0')
    {
        used++;
    }

    /* 如果 buf 里已经有内容，先用 '|' 隔开，例如拼成"超速|高温"这样 */
    if (used > 0 && used < buf_size - 1)
    {
        buf[used++] = '|';
    }

    /* 把 text 里的字符一个个搬进 buf；留最后一格给结尾符，不能写满 */
    while (text[i] != '\0' && used < buf_size - 1)
    {
        buf[used++] = text[i++];
    }

    buf[used] = '\0';  // 补上字符串结束标志，C 语言字符串必须有它才算完整
}


/**
 * @brief 记录一条告警变化日志
 */
static void AlarmLogPush(uint8_t alarm_mask)
{
    s_alarmLog[s_alarmLogWrite].tick_ms = xTaskGetTickCount();  // 在日志本当前页记下"报警发生的时间"
    s_alarmLog[s_alarmLogWrite].alarm_mask = alarm_mask;        // 再记下"当时有哪些告警"

    s_alarmLogWrite++;  // 页码往后挪一格，准备下次写
    /* 环形缓冲区：写到最后一页就绕回第一页，覆盖最老的那条日志 */
    if (s_alarmLogWrite >= VEHICLE_ALARM_LOG_SIZE)
    {
        s_alarmLogWrite = 0;
    }

    /* 日志条数最多记到缓冲区满，不能无限往上加 */
    if (s_alarmLogCount < VEHICLE_ALARM_LOG_SIZE)
    {
        s_alarmLogCount++;
    }
}


/* ===================== 对外接口实现 ===================== */

bool VehicleData_Init(void)
{
    memset(&s_vehicle, 0, sizeof(VehicleData_t));  // 把"车辆状态档案本"整本清零，从头开始
    memset(s_alarmLog, 0, sizeof(s_alarmLog));      // 告警日志本也一起擦干净

    s_alarmLogWrite = 0;  // 日志写指针回到开头
    s_alarmLogCount = 0;  // 日志条数归零

    /* 给车辆状态设置一组合理默认值，避免未接传感器时界面全为 0 */
    s_vehicle.cabin_temp = 25;    // 车内温度给个舒服的室温默认值
    s_vehicle.cabin_humi = 50;    // 湿度默认 50%
    s_vehicle.battery_mv = 12600; // 电池默认 12.6V（12600 毫伏）
    s_vehicle.soc = 100;          // 电量默认满格
    s_vehicle.coolant_temp = 60;  // 冷却液默认 60 摄氏度

    /* 用当前 tick 初始化时间戳，避免上电瞬间被误判为"数据陈旧" */
    s_vehicle.timestamp_ms = xTaskGetTickCount();      // CAN 数据的"保鲜时间"设为现在
    s_vehicle.sensor_timestamp_ms = xTaskGetTickCount(); // 传感器数据的"保鲜时间"也设为现在
    s_vehicle.sensor_consecutive_fail = 0;             // 还没开始读，连续失败次数为 0
    s_vehicle.sensor_offline = false;                  // 初始状态认为传感器在线

    s_dataMutex = xSemaphoreCreateMutex();  // 向 FreeRTOS 申请一把互斥锁（门禁卡）
    if (s_dataMutex == NULL)
    {
        return false;  // 连锁都没建成功，初始化失败
    }

    return true;
}


void VehicleData_UpdateFromCanFrame(const VehicleCanFrame_t *frame)
{
    uint16_t speed_x10 = 0;  // 临时装"车速×10"的整数，解析完再除以 10 还原真实车速
    uint16_t rpm = 0;        // 临时装发动机转速
    int16_t  coolant = 0;    // 临时装冷却液温度，用带符号类型因为可能是零下
    uint16_t battery = 0;    // 临时装电池电压（毫伏）
    uint8_t  soc = 0;        // 临时装电量百分比
    uint8_t  fault = 0;      // 临时装故障码

    if (frame == NULL || s_dataMutex == NULL)
    {
        return;  // 帧指针是空的、或锁还没建好，直接退出，避免访问非法内存
    }

    /* 上锁：从 take 到 give 之间只有我一个任务能改档案本，防止别的任务同时写把数据改乱 */
    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)
    {
        return;  // 没拿到锁就放弃（portMAX_DELAY 表示一直等，通常都会拿到）
    }

    s_vehicle.timestamp_ms = frame->tick_ms;  // 用这帧自带的时间刷新 CAN 数据的"保鲜时间"

    /*
     * 学习用私有 CAN 协议：
     *
     * 0x101：车速 / 转速
     *   data[0..1] = 车速 * 10，小端
     *   data[2..3] = 转速，小端
     *
     * 0x102：冷却液温度 / 电池电压 / SOC
     *   data[0]    = 冷却液温度，int8
     *   data[1..2] = 电池电压 mV，小端
     *   data[3]    = SOC，0~100
     *
     * 0x103：故障码
     *   data[0] = 故障码
     */
    /* 按报文 ID 分派：不同 ID 里装的数据含义不同，先看清"身份证号"再决定怎么解析 */
    switch (frame->id)
    {
        case VEHICLE_CAN_ID_speed:  // 车速/转速报文
        {
            /* 这帧至少要有 4 个字节才够解析，太少就是坏帧 */
            if (frame->dlc >= 4)
            {
                /* 小端拼装：低位字节在 data[0]，高位字节在 data[1]，把高位左移 8 位再"拼"起来 */
                speed_x10 = (uint16_t)(frame->data[0] | ((uint16_t)frame->data[1] << 8));  // 还原出"车速×10"
                rpm = (uint16_t)(frame->data[2] | ((uint16_t)frame->data[3] << 8));        // 同样方法拼出转速

                s_vehicle.speed_kph = speed_x10 / 10;  // 除以 10 还原真实车速（km/h）
                s_vehicle.rpm = rpm;                   // 记下转速
                s_vehicle.can_frame_count++;           // 成功解析一帧，计数 +1
            }
            else
            {
                s_vehicle.can_error_count++;  // 数据不够长，算一帧坏帧
            }
            break;
        }

        case VEHICLE_CAN_ID_POWER:  // 冷却液温度/电池电压/电量报文
        {
            if (frame->dlc >= 4)
            {
                /* data[0] 是带符号温度，强转成 int8_t 才能正确表示零下温度 */
                coolant = (int8_t)frame->data[0];
                /* 电压也是小端拼装：低字节在前，高字节左移 8 位补上 */
                battery = (uint16_t)(frame->data[1] | ((uint16_t)frame->data[2] << 8));
                soc = frame->data[3];  // 电量就一个字节，直接用

                /* 限幅：温度低于 -40 就按 -40 算，防止异常值把界面拉飞 */
                if (coolant < -40)
                {
                    coolant = -40;
                }
                /* 限幅：电量不能超过 100%，同理 */
                if (soc > 100)
                {
                    soc = 100;
                }

                s_vehicle.coolant_temp = (int8_t)coolant;  // 记下冷却液温度
                s_vehicle.battery_mv = battery;            // 记下电池电压
                s_vehicle.soc = soc;                       // 记下电量百分比
                s_vehicle.can_frame_count++;               // 成功解析一帧，计数 +1
            }
            else
            {
                s_vehicle.can_error_count++;  // 数据不够长，算一帧坏帧
            }
            break;
        }

        case VEHICLE_CAN_ID_STATUS:  // 故障码报文
        {
            if (frame->dlc >= 1)
            {
                fault = frame->data[0];      // 故障码就在第 0 个字节
                s_vehicle.fault_code = fault; // 记下故障码
                s_vehicle.can_frame_count++;  // 成功解析一帧，计数 +1
            }
            else
            {
                s_vehicle.can_error_count++;  // 连 1 个字节都没有，算坏帧
            }
            break;
        }

        default:
        {
            /* 未知 ID 不更新状态，只记录错误，体现“异常报文不污染数据”的设计 */
            s_vehicle.can_error_count++;
            break;
        }
    }

    xSemaphoreGive(s_dataMutex);  // 改完了，把门禁卡还回去，别的任务才能进来读写
}


void VehicleData_UpdateAdcRaw(uint16_t adc_raw)
{
    if (s_dataMutex == NULL)
    {
        return;  // 锁还没建好，不能安全改数据
    }

    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)  // 上锁后才动档案本
    {
        return;
    }

    s_vehicle.adc_raw = adc_raw;  // 把新的 ADC 原始值记进档案本
    xSemaphoreGive(s_dataMutex);  // 改完解锁
}


void VehicleData_UpdateCabin(uint8_t temp, uint8_t humi, bool valid)
{
    if (s_dataMutex == NULL)
    {
        return;
    }

    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)  // 上锁后才动档案本
    {
        return;
    }

    /* 本次温湿度读得准不准，决定是"更新数值"还是"记一次失败" */
    if (valid)
    {
        s_vehicle.cabin_temp = temp;  // 读成功，更新车内温度
        s_vehicle.cabin_humi = humi;  // 读成功，更新车内湿度

        /* 成功读取：清零连续失败、恢复在线、刷新时间戳 */
        s_vehicle.sensor_consecutive_fail = 0;            // 成功一次，连续失败就清零
        s_vehicle.sensor_offline = false;                 // 能读到数据，说明传感器在线
        s_vehicle.sensor_timestamp_ms = xTaskGetTickCount(); // 刷新"保鲜时间"，数据是最新的
    }
    else
    {
        /*
         * 读取失败：保留上一组有效值，避免界面剧烈跳变；
         * 累计失败次数，连续失败超阈值后标记离线，实现失败降级。
         */
        s_vehicle.sensor_error_count++;  // 总失败次数 +1（这个数只增不减，用于统计）

        /* 连续失败也 +1，但封顶在 255，防止 uint8_t 溢出绕回 0 */
        if (s_vehicle.sensor_consecutive_fail < 0xFF)
        {
            s_vehicle.sensor_consecutive_fail++;
        }

        /* 连续失败够多就判定传感器"掉线"，界面可以提示用户 */
        if (s_vehicle.sensor_consecutive_fail >= VEHICLE_SENSOR_FAIL_OFFLINE_THRESHOLD)
        {
            s_vehicle.sensor_offline = true;
        }
    }

    xSemaphoreGive(s_dataMutex);  // 改完解锁
}


void VehicleData_GetSnapshot(VehicleData_t *snapshot)
{
    if (snapshot == NULL || s_dataMutex == NULL)
    {
        return;
    }

    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)  // 上锁后才拷贝，保证拷到的是完整一致的一份
    {
        return;
    }

    /* 拍"快照"：把档案本整本拷一份给调用者，这样调用者拿到的是静态副本，读的时候不会被别人改乱 */
    memcpy(snapshot, &s_vehicle, sizeof(VehicleData_t));
    xSemaphoreGive(s_dataMutex);  // 拷贝完解锁
}


uint8_t VehicleData_CheckAlarms(void)
{
    uint8_t alarm = VEHICLE_ALARM_NONE;      // 本次算出来的告警位图，初始"没有任何告警"
    uint8_t old_alarm = VEHICLE_ALARM_NONE;  // 记下上一次的告警，等下对比有没有变化

    if (s_dataMutex == NULL)
    {
        return VEHICLE_ALARM_NONE;  // 锁没建好，没法安全读数据，当作无告警
    }

    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)  // 上锁后才检查状态
    {
        return VEHICLE_ALARM_NONE;
    }

    old_alarm = s_vehicle.alarm_mask;  // 先存旧告警，最后判断要不要记日志

    /* 逐项体检：哪个指标超了，就用 |= 把对应的 bit 拨到 1（|= 只点亮这位，不影响其他告警位） */
    if (s_vehicle.speed_kph > VEHICLE_SPEED_WARN_KPH)
    {
        alarm |= VEHICLE_ALARM_SPEED_HIGH;  // 超速，点亮"超速"告警
    }

    if (s_vehicle.coolant_temp >= VEHICLE_COOLANT_WARN_C)
    {
        alarm |= VEHICLE_ALARM_COOLANT_HIGH;  // 冷却液太热，点亮"高温"告警
    }

    if (s_vehicle.battery_mv < VEHICLE_BATTERY_LOW_MV)
    {
        alarm |= VEHICLE_ALARM_BATTERY_LOW;  // 电压太低，点亮"亏电"告警
    }

    if (s_vehicle.soc < VEHICLE_SOC_LOW_PERCENT)
    {
        alarm |= VEHICLE_ALARM_SOC_LOW;  // 电量太低，点亮"低电量"告警
    }

    if (s_vehicle.fault_code != 0)
    {
        alarm |= VEHICLE_ALARM_FAULT_CODE;  // 故障码非 0，点亮"故障码"告警
    }

    /* 传感器连续失败超阈值：判定离线 */
    if (s_vehicle.sensor_offline)
    {
        alarm |= VEHICLE_ALARM_SENSOR_ERROR;  // 传感器掉线，点亮"传感器故障"告警
    }

    /*
     * 数据新鲜度检查：CAN 或传感器长时间没有成功更新，
     * 说明数据源可能已经卡死/断线，即使数值看起来正常也不能信任。
     */
    {
        uint32_t now = xTaskGetTickCount();  // 取当前系统时间

        /* 用"现在 - 上次更新时间"算过了多久；超过阈值就说明数据不新鲜了（不能信旧数值） */
        if ((now - s_vehicle.timestamp_ms) > pdMS_TO_TICKS(VEHICLE_CAN_STALE_MS))
        {
            alarm |= VEHICLE_ALARM_DATA_STALE;  // CAN 数据太久没刷新，点亮"数据陈旧"告警
        }

        if ((now - s_vehicle.sensor_timestamp_ms) > pdMS_TO_TICKS(VEHICLE_SENSOR_STALE_MS))
        {
            /* 传感器超时未更新同样归入数据陈旧 */
            alarm |= VEHICLE_ALARM_DATA_STALE;
        }
    }

    s_vehicle.alarm_mask = alarm;  // 把这次算出的告警存回档案本

    /* 只在告警状态变化时写日志，避免日志被相同告警刷满 */
    if (alarm != old_alarm)
    {
        AlarmLogPush(alarm);  // 告警变了才记一条日志
    }

    xSemaphoreGive(s_dataMutex);  // 检查完解锁

    return alarm;  // 把告警位图返回给调用者
}


void VehicleData_AlarmToString(uint8_t alarm_mask, char *buf, uint16_t buf_size)
{
    if (buf == NULL || buf_size == 0)
    {
        return;
    }

    buf[0] = '\0';  // 先把输出缓冲区清空成空字符串

    if (alarm_mask == VEHICLE_ALARM_NONE)
    {
        strncpy(buf, "NONE", buf_size - 1);  // 一个告警都没有，直接写 "NONE"
        buf[buf_size - 1] = '\0';            // 强制补上结尾符，防止字符串没结束
        return;
    }

    /* 逐个 bit 检查：用 & 判断某一位是不是 1，是就把对应告警名拼进字符串，中间用 '|' 连接 */
    if (alarm_mask & VEHICLE_ALARM_SPEED_HIGH)
    {
        AlarmStringAppend(buf, buf_size, "SPEED_HIGH");  // 超速告警的文字
    }
    if (alarm_mask & VEHICLE_ALARM_COOLANT_HIGH)
    {
        AlarmStringAppend(buf, buf_size, "COOLANT_HIGH");  // 冷却液高温
    }
    if (alarm_mask & VEHICLE_ALARM_BATTERY_LOW)
    {
        AlarmStringAppend(buf, buf_size, "BATTERY_LOW");  // 电池电压低
    }
    if (alarm_mask & VEHICLE_ALARM_SOC_LOW)
    {
        AlarmStringAppend(buf, buf_size, "SOC_LOW");  // 电量低
    }
    if (alarm_mask & VEHICLE_ALARM_FAULT_CODE)
    {
        AlarmStringAppend(buf, buf_size, "FAULT_CODE");  // 有故障码
    }
    if (alarm_mask & VEHICLE_ALARM_SENSOR_ERROR)
    {
        AlarmStringAppend(buf, buf_size, "SENSOR_ERROR");  // 传感器故障
    }
    if (alarm_mask & VEHICLE_ALARM_DATA_STALE)
    {
        AlarmStringAppend(buf, buf_size, "DATA_STALE");  // 数据陈旧
    }
}


bool VehicleData_GetAlarmLog(uint8_t index, VehicleAlarmLog_t *log)
{
    uint8_t start = 0;  // 环形缓冲区里"最新一条日志"所在的位置
    uint8_t pos = 0;    // 根据 index 算出来的实际读取位置

    if (log == NULL || s_alarmLogCount == 0 || index >= s_alarmLogCount)
    {
        return false;  // 输出指针是空的、没有日志、或下标越界，都读不了
    }

    /*
     * index=0 表示最新一条日志。
     * 环形缓冲区写指针指向“下一个写入位置”，所以最新日志在 write-1。
     */
    if (s_alarmLogWrite == 0)
    {
        start = VEHICLE_ALARM_LOG_SIZE - 1;  // 写指针绕回了开头，最新一条就在最后一格
    }
    else
    {
        start = s_alarmLogWrite - 1;  // 最新一条就在写指针的前一格（写指针指向的是"下一个空位"）
    }

    if (index >= VEHICLE_ALARM_LOG_SIZE)
    {
        return false;  // 下标超过缓冲区容量，越界保护
    }

    /* 从最新那格往前倒 index 格，用 % 取余让它像倒着数圈一样绕回环形缓冲区 */
    pos = (uint8_t)((start + VEHICLE_ALARM_LOG_SIZE - index) % VEHICLE_ALARM_LOG_SIZE);

    log->tick_ms = s_alarmLog[pos].tick_ms;      // 把这条日志的时间拷给调用者
    log->alarm_mask = s_alarmLog[pos].alarm_mask; // 把这条日志的告警位图拷给调用者

    return true;
}


void VehicleData_ClearAlarmLog(void)
{
    memset(s_alarmLog, 0, sizeof(s_alarmLog));  // 日志本整本擦干净
    s_alarmLogWrite = 0;  // 写指针归零
    s_alarmLogCount = 0;  // 条数归零
}


void VehicleData_GetSensorHealth(uint8_t *consecutive_fail,
                                 bool *offline,
                                 uint32_t *last_ok_tick)
{
    if (s_dataMutex == NULL)
    {
        return;
    }

    if (xSemaphoreTake(s_dataMutex, portMAX_DELAY) != pdTRUE)  // 上锁后才读健康信息
    {
        return;
    }

    /* 三个参数都是"输出口"：调用者把变量地址传进来，函数把结果写进去；传 NULL 表示这项不关心 */
    if (consecutive_fail != NULL)
    {
        *consecutive_fail = s_vehicle.sensor_consecutive_fail;  // 把连续失败次数写出去
    }
    if (offline != NULL)
    {
        *offline = s_vehicle.sensor_offline;  // 把离线标志写出去
    }
    if (last_ok_tick != NULL)
    {
        *last_ok_tick = s_vehicle.sensor_timestamp_ms;  // 把最近一次成功读取的时间写出去
    }

    xSemaphoreGive(s_dataMutex);  // 读完解锁
}
