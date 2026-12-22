/**
 ******************************************************************************
 * @file    DHT11.c
 * @brief   DHT11 单总线温湿度驱动（工程级：超时保护 + 校验和验证）
 *
 * @note 可靠性改造要点（相对于原始版本）：
 *   1. 所有等待电平的 while 循环都有明确超时上限，传感器断线/损坏时不会死等，
 *      从根本上避免"传感器卡死导致整个任务永久阻塞"；
 *   2. 读取 5 字节后校验 buf[4] == buf[0]+buf[1]+buf[2]+buf[3]，
 *      校验不过直接返回错误码，绝不把被干扰的数据写入状态；
 *   3. 把"无应答"和"校验失败"区分为不同错误码，便于上层统计与定位问题；
 *   4. 读位函数返回 bool 成功标志，不再把"错误"和合法数据位 0 混为一谈。
 ******************************************************************************
 */

#include "DHT11.h"
#include <stddef.h>

/* 超时上限：SysTick 在 168MHz 下，一次循环约几微秒。
 * 1000 次约 1ms 级，足够覆盖 DHT11 的 80us 电平，又不会无限等待。 */
#define DHT11_BIT_WAIT_TIMEOUT   2000U

/* ===================== 底层引脚操作 ===================== */

static void DHT11_InputConfig(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;   // 装 GPIO 配置参数的"设置单"，填好后交给库函数统一配置引脚

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);   // 先给 GPIOB 上电（外设用之前必须先开时钟，否则配置无效）

    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_9;         // 选 PB9 这根线（DHT11 的数据脚就接在这里）
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IN;       // 设为输入模式：现在要"听"传感器说话
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;  // 引脚翻转速度设最高，输入模式下影响不大
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;      // 推挽输出类型（输入模式下不生效，保持默认）
    GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_UP;       // 内部上拉：没信号时把线拉高，避免悬空乱跳
    GPIO_Init(GPIOB, &GPIO_InitStructure);              // 把这张"设置单"真正写进硬件
}

static void DHT11_OutputConfig(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;   // 同样是 GPIO"设置单"，只是这次要把引脚配成输出

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);   // 先给 GPIOB 开时钟

    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_9;         // 还是 PB9 这根数据线
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_OUT;      // 设为输出模式：主机要先主动"喊话"
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;  // 输出翻转速度设最高
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;      // 推挽输出：高低电平都能主动驱动
    GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_UP;       // 内部上拉，空闲时保持高电平
    GPIO_Init(GPIOB, &GPIO_InitStructure);              // 提交配置，让 PB9 变成输出
}

/**
 * @brief 等待指定电平出现，带超时
 * @param level: 0=等待低电平，1=等待高电平
 * @return true=等到了目标电平，false=超时
 */
static bool DHT11_WaitLevel(uint8_t level)   // level 是想要等的电平：0=低，1=高
{
    uint32_t timeout = 0;   // 超时计数器：数"等了多少圈"，防止传感器坏掉时一直死等

    /* 一直读 PB9 的电平，直到它变成我们想要的 level 才往下走 */
    while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) != level)   // 读 PB9 当前电平（0=低，1=高）
    {
        /* 每等一圈就加一次计数，超过上限就放弃，绝不在这一句上卡死 */
        if (++timeout > DHT11_BIT_WAIT_TIMEOUT)   // 先加 1 再判断是否超过 2000 次上限
        {
            return false;   // 超时：认为传感器没应答或线断了
        }
    }

    return true;   // 在超时前等到了目标电平
}

/**
 * @brief 发送起始信号
 */
static void DHT11_Start(void)
{
    DHT11_OutputConfig();   // 先把 PB9 切成输出：主机要先"喊话"

    GPIO_ResetBits(GPIOB, GPIO_Pin_9);   // 把线拉低：告诉传感器"我要开始读了"
    delay_ms(20);                        // 低电平保持 20ms，给传感器足够长的起始信号
    GPIO_SetBits(GPIOB, GPIO_Pin_9);     // 把线拉高，准备把总线交给传感器
    delay_us(30);                        // 高电平保持 30us，随后传感器会回一个应答信号

    DHT11_InputConfig();                 // 把 PB9 切回输入：接下来改成"听"传感器回答
}

/**
 * @brief 读取一个数据位，带超时
 * @param bit: 输出读到的位
 * @return true=成功读到一位，false=等待超时
 */
static bool DHT11_ReadBit(uint8_t *bit)   // bit 是"出口"：读到的 0 或 1 通过它带回去
{
    /* 每位以 50us 低电平开始：先等低电平出现，再等它结束变高 */
    if (!DHT11_WaitLevel(0))   // 等这一位的起始低电平，等不到（超时）就返回失败
    {
        return false;
    }
    if (!DHT11_WaitLevel(1))   // 再等电平变高（低电平结束），同样带超时保护
    {
        return false;
    }

    /* 高电平 26~28us 表示 0，70us 表示 1；延时 40us 后采样 */
    delay_us(40);   // 故意在高电平的"中间时刻"采样：是 0 的话此刻已变低，是 1 的话仍为高
    *bit = (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) != 0) ? 1U : 0U;   // 此刻是高就记 1，是低就记 0，写回给调用者

    return true;   // 成功读到一位
}

/* ===================== 对外接口 ===================== */

DHT11_Result_t DHT11_ReadData(uint8_t *temp, uint8_t *humi)   // temp/humi 是"出口"：读到的温度、湿度经它们交回上层
{
    uint8_t buf[5] = {0};   // 装传感器发来的 5 个字节：湿度整数/小数、温度整数/小数、校验和
    uint8_t checksum = 0;   // 放"自己算出来的校验和"，用来和传感器给的对比
    int i = 0;              // 外层循环计数：数读到第几个字节（共 5 个）
    int y = 0;              // 内层循环计数：数一个字节里读到第几位（共 8 位）

    /* 先检查两个"出口"地址是否有效，防止往空地址写数据导致程序崩溃 */
    if ((temp == NULL) || (humi == NULL))   // 只要有一个是空指针就不能用
    {
        return DHT11_ERR_NO_RESPONSE;       // 直接返回错误码
    }

    DHT11_Start();   // 先发起始信号，把传感器"叫醒"

    /* 传感器应答：先低后高，任一步超时都判定为无响应 */
    if (!DHT11_WaitLevel(0))   // 等传感器拉低应答，超时说明传感器没反应
    {
        return DHT11_ERR_NO_RESPONSE;
    }
    if (!DHT11_WaitLevel(1))   // 再等它拉高结束应答，超时同样算无响应
    {
        return DHT11_ERR_NO_RESPONSE;
    }

    /* 读取 40 位数据：5 个字节 × 每字节 8 位，先收到的位放在高位 */
    for (i = 0; i < 5; i++)      // 依次读 5 个字节
    {
        for (y = 0; y < 8; y++)  // 每个字节由 8 个 bit 拼成
        {
            uint8_t bit = 0;   // 临时装刚读出来的这一位（0 或 1）

            if (!DHT11_ReadBit(&bit))   // 读一位；读失败（超时）就立刻报错退出
            {
                return DHT11_ERR_NO_RESPONSE;
            }

            buf[i] = (uint8_t)((buf[i] << 1) | bit);   // 先左移腾出最低位，再把新位塞进去（高位先到）
        }
    }

    /* 校验和验证：前 4 字节之和应等于第 5 字节，用来发现传输中被干扰的坏数据 */
    checksum = (uint8_t)(buf[0] + buf[1] + buf[2] + buf[3]);   // 自己把前 4 字节加起来
    if (checksum != buf[4])   // 和传感器给的第 5 字节对不上，说明数据不可信
    {
        return DHT11_ERR_CHECKSUM;   // 返回"校验失败"，绝不把坏数据交出去
    }

    *humi = buf[0];   // 第 1 字节是湿度整数，交给上层
    *temp = buf[2];   // 第 3 字节是温度整数，交给上层

    return DHT11_OK;   // 一切正常，返回成功
}
