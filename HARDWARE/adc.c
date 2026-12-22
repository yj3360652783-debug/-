/**
 ******************************************************************************
 * @file    adc.c
 * @brief   ADC1 驱动：把 PA0 引脚上的模拟电压转换成 12 位数字量
 *
 * @note
 *   硬件连接：PA0 = ADC1 的通道 0（ADC123_IN0）。本工程把它当作
 *             "车辆辅助模拟量输入"，可扩展为踏板开度、光照等传感器。
 *
 *   工作方式：独立模式 / 12 位分辨率 / 软件触发 / 单通道单次转换。
 *   ADC 时钟：PCLK2(84MHz) ÷ 4 = 21MHz（符合 ADC 不超过 36MHz 的要求）。
 *
 *   分工说明：本文件只负责"初始化 ADC 外设"，不负责等待转换完成。
 *             发起转换和等待 EOC 都在 main.c::Sensor_Task 里完成，
 *             且等待带超时保护，避免 ADC 异常时任务永久卡死。
 ******************************************************************************
 */

#include "adc.h"


/**
 * @brief 初始化 ADC1，使 PA0 具备模拟量采集能力
 * @note  标准流程：开时钟 → 配 GPIO 为模拟输入 → 配通用 ADC → 配 ADC1 参数
 *        → 配规则通道 → 使能 ADC。配置完成后需由任务调用
 *        ADC_SoftwareStartConv(ADC1) 才会真正开始一次转换。
 */
void ADC1_config(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;        // GPIO 的"配置设置单"：告诉库函数 PA0 该怎么工作
    ADC_CommonInitTypeDef ADC_CommonInitStructure;  // ADC 公共参数"设置单"：模式、时钟分频等几个 ADC 共用的东西
    ADC_InitTypeDef ADC_InitStructure;         // ADC1 本体参数"设置单"：分辨率、触发方式等

	/* 1. 打开 ADC1 外设时钟和 GPIOA 时钟（外设使用前必须先开时钟） */
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);     // 给 ADC1 上电
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);    // 给 GPIOA 上电（PA0 属于 GPIOA）

	/* 2. 配置 PA0 为模拟输入模式：ADC 引脚必须设为 AN，且不接上下拉，
	      否则外部电压会被内部电阻拉偏，采样不准 */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;       // 选 PA0 这根引脚（ADC1 的通道 0）
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AN;    // AN = 模拟输入：让外部电压原样进 ADC，不走数字逻辑
    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_NOPULL;// 不接内部上下拉：否则会拉偏被测电压，测不准
    GPIO_Init(GPIOA, &GPIO_InitStructure);          // 把这张"设置单"写进硬件

	/* 3. 通用 ADC 配置：多/单 ADC 的工作模式、时钟分频、DMA、采样延迟 */
    ADC_CommonInitStructure.ADC_Mode = ADC_Mode_Independent;              /* 独立模式：只用 ADC1一个，不和别的 ADC 配合 */
    ADC_CommonInitStructure.ADC_Prescaler = ADC_Prescaler_Div4;           /* 84MHz/4=21MHz，ADC 时钟不能超过 36MHz */
    ADC_CommonInitStructure.ADC_DMAAccessMode = ADC_DMAAccessMode_Disabled;/* 单通道不用 DMA，手动读结果即可 */
    ADC_CommonInitStructure.ADC_TwoSamplingDelay = ADC_TwoSamplingDelay_5Cycles; /* 两次采样之间隔 5 个周期 */
    ADC_CommonInit(&ADC_CommonInitStructure);   // 提交公共配置，让时钟分频等设置生效

    /* 4. 配置 ADC1 本体参数 */
    ADC_InitStructure.ADC_Resolution = ADC_Resolution_12b;              /* 12 位：结果 0~4095 */
    ADC_InitStructure.ADC_ScanConvMode = DISABLE;                        /* 单通道，关闭扫描 */
    ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;                  /* 单次转换：触发一次采一次 */
    ADC_InitStructure.ADC_ExternalTrigConvEdge = ADC_ExternalTrigConvEdge_None; /* 无外部触发，软件触发 */
    ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;               /* 数据右对齐，读到的值即电压码 */
    ADC_InitStructure.ADC_NbrOfConversion = 1;                           /* 规则序列里只有 1 个通道 */
    ADC_Init(ADC1, &ADC_InitStructure);   // 提交 ADC1 本体的配置

    /* 5. 配置规则通道：把通道 0(PA0)放到序列第 1 位，采样时间 3 周期。
          采样时间越长的抗干扰越好但越慢；3 周期适合本例的一般用途 */
    ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1, ADC_SampleTime_3Cycles);   // 第 1 个参数=用 ADC1，第 2 个=通道0(PA0)，第 3 个=排序列第1位，第 4 个=采样 3 周期

    /* 6. 使能 ADC1，此后软件触发即可开始转换 */
    ADC_Cmd(ADC1, ENABLE);   // 给 ADC1 上"总开关"，但此时还没开始转换，要等软件触发
}
