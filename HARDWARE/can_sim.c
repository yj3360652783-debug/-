/**
 ******************************************************************************
 * @file    can_sim.c
 * @brief   软件模拟 CAN 数据源
 *
 * @note
 *   为什么默认使用模拟 CAN？
 *
 *   1. 不需要真实车辆，也不需要 CAN 收发器，就能学习完整工程链路；
 *   2. 避免 PB9 与 DHT11 引脚冲突（STM32F407 默认 CAN1_TX 复用到 PB9）；
 *   3. 后续接真实 CAN 时，只需把本文件替换成硬件 CAN 接收任务。
 *
 *   本项目模拟的数据是“学习用私有协议”，不是某个真实车型的原厂 CAN 协议。
 ******************************************************************************
 */

#include "stm32f4xx.h"
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "vehicle_config.h"
#include "vehicle_types.h"
#include "can_sim.h"
#include "watchdog.h"


/* ===================== 内部静态变量 ===================== */

/* CAN 模拟帧队列句柄 */
static QueueHandle_t s_canQueue = NULL;                 // 传送带的"编号"：靠它才能往 CAN 队列里放帧、取帧

/* 队列发送失败计数：xQueueSend 返回 errQUEUE_FULL 时递增 */
static volatile uint32_t s_queueFullCount = 0;          // 小本本：记下"队列满了没送进去"的次数，用来看系统堵不堵

/* 队列长度：足够缓存短时间内生成的模拟帧 */
#define CAN_SIM_QUEUE_LENGTH    16                       // 这条传送带最多能同时放 16 帧


/* ===================== 工具函数 ===================== */

/**
 * @brief 小端填充 16 位数据
 */
static void PutU16LE(uint8_t *buf, uint16_t value)
{
    /* 小端存放：把一个 16 位数掰成两半，低字节放前面、高字节放后面 */
    buf[0] = (uint8_t)(value & 0xFF);        // 抠出低 8 位（数的"小半截"）放到第 0 个字节
    buf[1] = (uint8_t)((value >> 8) & 0xFF); // 右移 8 位再抠出高 8 位（数的"大半截"）放到第 1 个字节
}


/**
 * @brief 向 CAN 队列投递一帧，失败时累计计数
 * @note 非阻塞发送；队列满时不等待，避免模拟数据源拖慢整个系统。
 */
static void CanQueueSend(const VehicleCanFrame_t *frame)
{
    /* 把一帧塞进队列；塞不进去就记账，绝不等在这儿耽误事 */
    if (xQueueSend(s_canQueue, frame, 0) != pdPASS)   // 末尾参数 0 = 非阻塞：队列满了立刻走人，不原地排队等待
    {
        s_queueFullCount++;                          // 队列满了没送进去，在小本本上记一次
    }
}


/**
 * @brief 根据相位生成模拟车速
 * @note 0~129 km/h 循环变化，便于观察高速告警
 */
static uint16_t SimSpeed(uint32_t phase)
{
    return (uint16_t)((phase * 7U) % 130U);  // 用计数相位算车速：乘 7 再对 130 取余，让速度在 0~129 之间来回跳
}


/**
 * @brief 根据车速生成模拟转速
 */
static uint16_t SimRpm(uint16_t speed)
{
    uint32_t rpm = 800UL + (uint32_t)speed * 25UL;  // 临时算转速：怠速 800 起步，车速越高转速越高

    /* 转速封顶，不能超过 7000，免得算出离谱的数字 */
    if (rpm > 7000UL)
    {
        rpm = 7000UL;                                // 超过天花板就按住 7000
    }

    return (uint16_t)rpm;
}


/**
 * @brief 生成模拟冷却液温度
 * @note 60~104 摄氏度循环变化，便于观察高温告警
 */
static int8_t SimCoolant(uint32_t phase)
{
    uint32_t t = 60UL + ((phase / 10UL) % 45UL);  // 临时算水温：从 60 度起步，对 45 取余让它在 60~104 度循环
    return (int8_t)t;
}


/**
 * @brief 生成模拟电池电压
 * @note 13800mV 逐步降到 10850mV，便于观察低压告警
 */
static uint16_t SimBattery(uint32_t phase)
{
    uint32_t battery = 13800UL - ((phase % 60UL) * 50UL);  // 临时算电压：从 13800mV 一格一格降到 10850mV
    return (uint16_t)battery;
}


/**
 * @brief 生成模拟 SOC
 * @note 100% 逐步降到 16%，便于观察低电量告警
 */
static uint8_t SimSoc(uint32_t phase)
{
    uint32_t soc = 100UL - ((phase / 8UL) % 85UL);  // 临时算电量：从 100% 慢慢掉到 16%
    return (uint8_t)soc;
}


/**
 * @brief 生成模拟故障码
 * @note 周期性出现 0x02，便于观察故障码告警
 */
static uint8_t SimFault(uint32_t phase)
{
    uint32_t p = phase % 40UL;  // 把长长的计数相位压到 0~39 这一小段循环里

    /* 只有落在第 36~38 这一小段时间才报告故障码，其余时间报正常 */
    if (p >= 36UL && p < 39UL)
    {
        return 0x02;            // 故障码 0x02：模拟"这会儿出故障了"
    }

    return 0x00;                // 0x00：一切正常
}


/* ===================== 对外接口实现 ===================== */

bool CANSim_CreateQueue(void)
{
    s_canQueue = xQueueCreate(CAN_SIM_QUEUE_LENGTH, sizeof(VehicleCanFrame_t));  // 造一条传送带：16 个位置，每格刚好放一整帧 CAN 数据
    s_queueFullCount = 0;                                                        // 队列是全新的，满次数账本清零

    return (s_canQueue != NULL);  // 传送带造出来（句柄不是空）就算成功
}


void *CANSim_GetQueueHandle(void)
{
    return (void *)s_canQueue;  // 把传送带编号交出去，别人拿着它才能从队列里取帧
}


uint32_t CANSim_GetQueueFullCount(void)
{
    return s_queueFullCount;  // 把"队列满、没送进去"的累计次数报出去，方便外面看拥塞
}


void CANSim_Task(void *arg)
{
    VehicleCanFrame_t frame;     // 临时盒子：每轮装一帧要发出去的 CAN 数据，用完下一轮再擦干净重装
    uint32_t phase = 0;          // 计数器：记录这是第几轮，用它当"剧本"算出各种模拟数据
    uint16_t speed = 0;          // 临时盒子：装本轮算出来的车速
    uint16_t rpm = 0;            // 临时盒子：装本轮算出来的发动机转速
    int8_t coolant = 0;          // 临时盒子：装本轮算出来的冷却液温度（摄氏度）
    uint16_t battery = 0;        // 临时盒子：装本轮算出来的电池电压（毫伏 mV）
    uint8_t soc = 0;             // 临时盒子：装本轮算出来的剩余电量百分比
    uint8_t fault = 0;           // 临时盒子：装本轮算出来的故障码

    (void)arg;

    /* 死循环：这个任务一直在后台跑，每隔一段时间造一批假数据发出去 */
    while (1)
    {
        phase = xTaskGetTickCount() / VEHICLE_CAN_SIM_PERIOD_MS;  // 用系统节拍算出"第几轮"，让假数据按节奏变化

        /* 按剧本算出本轮的车速、转速、水温、电压、电量、故障码 */
        speed = SimSpeed(phase);       // 算出车速
        rpm = SimRpm(speed);           // 根据车速算出转速
        coolant = SimCoolant(phase);   // 算出冷却液温度
        battery = SimBattery(phase);   // 算出电池电压
        soc = SimSoc(phase);           // 算出剩余电量
        fault = SimFault(phase);       // 算出故障码

        memset(&frame, 0, sizeof(VehicleCanFrame_t));  // 先把临时盒子擦干净，别混进上一轮的旧数据
        frame.tick_ms = xTaskGetTickCount();           // 盖上"时间戳"：记下这帧是啥时刻造出来的

        /* 帧 1：车速 + 转速（一帧里塞两个数据，省带宽） */
        frame.id = VEHICLE_CAN_ID_speed;                       // 贴上车速帧的"标签"，别人靠它认出这是车速帧
        frame.dlc = 4;                                         // 声明本帧有 4 个有效数据字节
        PutU16LE(frame.data, (uint16_t)(speed * 10U));          // 车速放大 10 倍（保留 1 位小数），小端写进前 2 个字节
        PutU16LE(&frame.data[2], rpm);                         // 转速小端写进后 2 个字节
        CanQueueSend(&frame);                                  // 非阻塞地把这一帧丢上传送带，队列满就跳过

        /* 帧 2：冷却液温度 + 电池电压 + SOC */
        memset(&frame, 0, sizeof(VehicleCanFrame_t));  // 换一帧前先擦干净临时盒子
        frame.tick_ms = xTaskGetTickCount();           // 重新盖上本帧的时间戳
        frame.id = VEHICLE_CAN_ID_POWER;               // 贴上"动力/电源帧"的标签
        frame.dlc = 4;                                 // 同样是 4 个有效字节
        frame.data[0] = (uint8_t)coolant;              // 第 0 个字节放水温（1 个字节够装）
        PutU16LE(&frame.data[1], battery);             // 电压较大，占 2 个字节，小端放在第 1、2 字节
        frame.data[3] = soc;                           // 第 3 个字节放电量百分比
        CanQueueSend(&frame);                          // 丢上传送带，非阻塞

        /* 帧 3：故障码 */
        memset(&frame, 0, sizeof(VehicleCanFrame_t));  // 擦干净临时盒子
        frame.tick_ms = xTaskGetTickCount();           // 盖上时间戳
        frame.id = VEHICLE_CAN_ID_STATUS;              // 贴上"状态帧"的标签
        frame.dlc = 1;                                 // 这一帧只有 1 个有效字节
        frame.data[0] = fault;                         // 唯一的数据字节装故障码
        CanQueueSend(&frame);                          // 丢上传送带，非阻塞

        /* 上报心跳：告诉看门狗"我这一轮活干完了，还活着" */
        Watchdog_Beat(WD_BIT_CAN_SIM);                 // 在心跳名单上给 CAN 模拟任务签到，更新时间戳

        vTaskDelay(VEHICLE_CAN_SIM_PERIOD_MS);         // 休息一个周期再干下一轮，别把 CPU 占满
    }
}
