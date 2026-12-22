/**
 ******************************************************************************
 * @file    watchdog.c
 * @brief   软件心跳 + 独立看门狗(IWDG)健康监控实现
 *
 * @note 为什么用 IWDG 而不是 WWDG：
 *   IWDG 由内部独立 RC 时钟(LSI)驱动，即使主时钟失效仍能工作，
 *   更适合检测"程序跑飞/任务死锁"这类严重故障。
 *
 * @note 喂狗策略（关键）：
 *   只有在所有关键任务心跳都新鲜时才喂狗。任何一个任务卡死，
 *   监控任务就停止喂狗，IWDG 超时后复位系统。
 *   这样"传感器死等""解析任务阻塞"等问题不会让设备永久僵死。
 ******************************************************************************
 */

#include "stm32f4xx.h"
#include "FreeRTOS.h"
#include "task.h"

#include "vehicle_config.h"
#include "uart.h"
#include "watchdog.h"

/* ===================== 内部静态变量 ===================== */

/* 各任务最近一次心跳时间（tick），数组下标对应 bit 序号 */
static volatile uint32_t s_lastBeat[5] = {0, 0, 0, 0, 0};  // 心跳签到簿：5 个格子各记一个任务"最后打卡的时刻"，多久没打卡就知道谁卡住了

/* 记录最近一次因心跳超时而拒绝喂狗，便于串口定位问题 */
static bool s_haltFed = false;  // 小旗子： true 表示"已经因为有人心跳超时而停止喂狗了"，用来避免反复刷屏报错


/* ===================== 工具函数 ===================== */

/**
 * @brief 根据 bit 得到数组下标
 */
static uint32_t BitToIndex(uint32_t bit)
{
    /* 把"心跳位"翻译成签到簿的下标：每个任务一个专属格子 */
    switch (bit)
    {
        case WD_BIT_CAN_SIM:   return 0U;          // CAN 模拟任务 → 第 0 格
        case WD_BIT_CAN_PARSE: return 1U;          // CAN 解析任务 → 第 1 格
        case WD_BIT_SENSOR:    return 2U;          // 传感器任务   → 第 2 格
        case WD_BIT_ALARM:     return 3U;          // 告警任务     → 第 3 格
        case WD_BIT_DISPLAY:   return 4U;          // 显示任务     → 第 4 格
        default:               return 0xFFFFFFFFU; // 不认识的位 → 返回特殊值表示"查无此人"
    }
}


/* ===================== 对外接口 ===================== */

bool Watchdog_Init(void)
{
    uint32_t now = xTaskGetTickCount();  // 记下当前系统节拍，当"起点时间"用
    uint32_t i = 0;                      // 计数器：挨个遍历签到簿的 5 个格子

    /* 所有心跳初始化为当前时间，避免启动阶段误判超时 */
    for (i = 0; i < 5U; i++)
    {
        s_lastBeat[i] = now;             // 每个格子都先填"现在"，相当于开局全员签到，别一上来就被判超时
    }
    s_haltFed = false;                   // 小旗子放下：一开始一切正常，没有停止喂狗

    /*
     * IWDG 配置：
     *   LSI 约 32kHz，预分频 32 → 约 1kHz，
     *   Reload = VEHICLE_WATCHDOG_TIMEOUT_MS → 约 3s 溢出。
     * 监控任务每 VEHICLE_WATCHDOG_FEED_MS(500ms) 检查并喂狗，远小于溢出时间。
     */
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);              // 先"解锁"看门狗的配置寄存器，否则写不进去
    IWDG_SetPrescaler(IWDG_Prescaler_32);                      // 设分频 32，把时钟放慢到约 1kHz
    IWDG_SetReload((uint16_t)VEHICLE_WATCHDOG_TIMEOUT_MS);     // 设"倒计时"初值：数到头（约 3 秒）就复位
    IWDG_ReloadCounter();                                      // 先重新装满倒计时，让看门狗从完整时间开始数
    IWDG_Enable();                                             // 正式启动看门狗，从此刻起必须按时喂它

    return true;
}


void Watchdog_Beat(uint32_t bit)
{
    uint32_t index = BitToIndex(bit);  // 把传进来的心跳位翻译成签到簿的下标

    /* 位不认识就啥也不干，避免写错格子 */
    if (index == 0xFFFFFFFFU)
    {
        return;                        // 查无此人，直接返回
    }

    s_lastBeat[index] = xTaskGetTickCount();  // 签到：把这个任务的"最后打卡时刻"更新成现在
}


void Watchdog_MonitorTask(void *arg)
{
    uint32_t now = 0;            // 临时盒子：装"这一轮检查的当前时刻"
    uint32_t i = 0;              // 计数器：挨个翻签到簿的格子
    bool allAlive = true;        // 开关：默认"全员都活着"，一旦发现有人超时就把它扳成 false
    const uint32_t bits[5] = {   // 名单：记下 5 个关键任务各自的心跳位（备用，方便以后扩展打印）
        WD_BIT_CAN_SIM, WD_BIT_CAN_PARSE, WD_BIT_SENSOR,
        WD_BIT_ALARM, WD_BIT_DISPLAY
    };

    (void)arg;

    /* 死循环：这个"保安"任务反复巡逻，定时检查所有任务的心跳并决定喂不喂狗 */
    while (1)
    {
        now = xTaskGetTickCount();  // 拍下当前时刻，作为这轮判断的基准
        allAlive = true;            // 每轮重新假设大家都活着，再逐一去核实

        /* 逐个核对签到簿：谁太久没打卡，就说明谁可能卡死了 */
        for (i = 0; i < 5U; i++)
        {
            /* 用"现在 - 最后打卡时刻"算出多久没动静，超过门槛就算它死了 */
            if ((now - s_lastBeat[i]) > pdMS_TO_TICKS(VEHICLE_TASK_HEARTBEAT_TIMEOUT_MS))
            {
                allAlive = false;  // 抓到一个超时的，把"全员健康"开关关掉
                break;             // 已经确认有人出问题，不用再查后面的了
            }
        }

        /* 同时检查硬件看门狗要求的位是否都已配置（防御性编程） */
        if (WD_ALL_BITS == 0U)
        {
            allAlive = false;      // 连监控位都没配，属于配置错误，也当作不正常处理
        }

        /* 关键决策：只有全员心跳都新鲜才喂狗；否则故意不喂，让看门狗复位系统 */
        if (allAlive)
        {
            IWDG_ReloadCounter();   /* 全部正常，喂狗 */

            /* 如果之前报过"停止喂狗"，现在恢复了，就发条消息告诉大家虚惊一场 */
            if (s_haltFed)
            {
                USART1_SendString("WD: recovered, all tasks alive again\r\n");
                s_haltFed = false;  // 放下小旗子，恢复正常状态
            }
        }
        else
        {
            /*
             * 有任务卡死：停止喂狗。
             * IWDG 将在溢出后复位系统，实现自动恢复。
             */
            /* 只在第一次发现异常时打印一次，避免每轮刷屏；同时插上小旗子 */
            if (!s_haltFed)
            {
                USART1_SendString("WD: task heartbeat timeout, stop feeding -> reset soon\r\n");
                s_haltFed = true;   // 插上小旗子：记住已经停喂了
            }
            /* 注意：这里什么都不做就是"不喂狗"，倒计时到点后芯片自动重启 */
        }

        vTaskDelay(pdMS_TO_TICKS(VEHICLE_WATCHDOG_FEED_MS));  // 休息一会儿再巡逻下一轮，别一直占着 CPU

        (void)bits; /* 保留数组以备扩展按位打印，消除未使用警告 */
    }
}
