/**
******************************************************************************
* @file    uart.c
* @author  yj3360652783@126.com
* @brief   利用USART外设实现板子与计算机和手机之间的通信
* @note    板子型号为：大越创新STM32F407ZET6
		   USB串口 		USART1：  TX -- PA9		RX -- PA10
		   蓝牙模块 		USART2：  TX -- PA2		RX -- PA3
		   ESP8266模块	USART3：  TX -- PB10    RX -- PB11
******************************************************************************
**/


#include "uart.h"
#include "stdio.h"


/**
 * @brief USART1 接收中断
 * @note  把电脑串口助手发来的数据原样转发给 ESP8266（USART3），方便直接调试 AT 指令
 */
void USART1_IRQHandler(void)
{
	uint8_t data = 0;   // 临时小盒子：装刚收到的那一个字节
	/* 只有"接收寄存器非空"（确实收到了数据）才进来处理，避免误触发 */
	if(USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
	{
		data = USART_ReceiveData(USART1);              // 读取电脑发来的字节
		USART_SendData(USART3,(uint16_t)data);         // 转发给 ESP8266
		while(USART_GetFlagStatus(USART3, USART_FLAG_TXE) == RESET);  // 等待发送完成（TXE 空了才能发下一个）
	}
}


/**
 * @brief USART2 接收中断
 * @note  把蓝牙模块发来的数据转发给 USART1（电脑串口）
 */
void USART2_IRQHandler(void)
{
	uint8_t data = 0;   // 临时小盒子：装蓝牙刚发来的那一个字节
	/* 只有"接收寄存器非空"（确实收到了数据）才进来处理 */
	if(USART_GetITStatus(USART2, USART_IT_RXNE) != RESET)
	{
		data = USART_ReceiveData(USART2);              // 读取蓝牙发来的字节
		USART_SendData(USART1,(uint16_t)data);         // 转发给电脑串口
		while(USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);  // 等电脑串口把字节发出去
	}
}


/*
void USART3_IRQHandler(void)
{
	uint8_t data = 0;
	if(USART_GetITStatus(USART3, USART_IT_RXNE) != RESET)
	{
		data = USART_ReceiveData(USART3);
		USART_SendData(USART1,(uint16_t)data);
		while(USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
	}
}
*/


/**
 * @brief 通过 USART3 发送字符串（发 AT 指令给 ESP8266）
 */
void USART3_SendString(char *string)
{
	while( *string != '\0' )        // 遍历字符串直到结束符 '\0'
	{
		USART_SendData( USART3, *string);   // 发送一个字节
		string++;   // 指针往后挪一格，指向下一个字符
		while( USART_GetFlagStatus( USART3, USART_FLAG_TXE)== RESET );  // 等待发送寄存器空，空了才能发下一个
	}
}


/**
 * @brief 通过 USART3 发送指定长度的数据（发 MQTT 二进制报文给 ESP8266）
 * @param string: 数据首地址
 * @param len:    字节数（MQTT 报文含二进制数据，不能用 '\0' 判断结束）
 */
void USART3_SendByte(char *string, uint32_t len)
{
	/* 按字节数发送：len 减到 0 就停，适合中间可能含 0 的二进制报文 */
	while( len-- )
	{
		USART_SendData( USART3, *string);   // 发当前指针指向的那个字节
		string++;   // 指针往后挪一格
		while( USART_GetFlagStatus( USART3, USART_FLAG_TXE)== RESET );  // 等这一字节发完
	}
}


/**
 * @brief 通过 USART1 发送字符串（打印调试信息到电脑串口助手）
 */
void USART1_SendString(char *string)
{
	while( *string != '\0' )   // 一个字符一个字符发，遇到 '\0' 说明字符串到头了
	{
		USART_SendData( USART1, *string);   // 发当前字符
		string++;   // 指针往后挪一格
		while( USART_GetFlagStatus( USART1, USART_FLAG_TXE)== RESET );  // 等发送寄存器空
	}
}


/**
 * @brief 通过 USART1 发送指定长度的数据
 */
void USART1_SendByte(char *string, uint32_t len)
{
	/* 按字节数发送：len 减到 0 就停，不受数据中是否出现 '\0' 影响 */
	while( len-- )
	{
		USART_SendData( USART1, *string);   // 发当前字节
		string++;   // 指针往后挪一格
		while( USART_GetFlagStatus( USART1, USART_FLAG_TXE)== RESET );  // 等这一字节发完
	}
}


/**
 * @brief 初始化 USART1（PA9-TX / PA10-RX），115200bps
 * @note  按"开时钟→配GPIO→配复用→配串口→配中断→使能"的标准流程
 */
void USART1_Config(u32 Baud)
{
	// 1.定义GPIO、NVIC、USART结构体变量
	GPIO_InitTypeDef  GPIO_InitStructure;   // GPIO 配置"设置单"：规定 TX/RX 引脚怎么工作
	NVIC_InitTypeDef NVIC_InitStructure;    // 中断配置"设置单"：决定这个串口中断的优先级
	USART_InitTypeDef USART_InitStructure;  // 串口配置"设置单"：波特率、数据位、校验方式等
	
	// 2.打开GPIOA、USART1的时钟
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);   // 先给 USART1 外设上电
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);    // 再给 GPIOA 上电（PA9/PA10 在里面）
	
	// 3.对GPIO进行赋值：PA9(TX)、PA10(RX) 设为复用推挽
	GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_9|GPIO_Pin_10;   // 一次配两根脚：9 是发送 TX，10 是接收 RX
	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF;             // 复用模式：引脚交给串口外设接管，不再是普通 GPIO
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;        // 引脚翻转速度设最高
	GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;            // 推挽输出：高低电平都能主动驱动
	GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_NOPULL;         // 不接内部上下拉，电平由串口线另一头决定
	GPIO_Init(GPIOA, &GPIO_InitStructure);                    // 把 GPIO 设置单写进硬件
	
	// 4.将PA9与PA10复用为USART1的TX/RX功能
	GPIO_PinAFConfig(GPIOA, GPIO_PinSource9, GPIO_AF_USART1);   // 把 PA9 复用成 USART1 的发送脚 TX
	GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_USART1);  // 把 PA10 复用成 USART1 的接收脚 RX
	
	// 5.对USART进行赋值：8数据位、1停止位、无校验、不分流、收发全双工
	USART_InitStructure.USART_BaudRate = Baud;                       // 波特率：每秒传多少位，两边必须设成一样
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;      // 一帧 8 个数据位
	USART_InitStructure.USART_StopBits = USART_StopBits_1;           // 1 个停止位
	USART_InitStructure.USART_Parity = USART_Parity_No;              // 不做奇偶校验
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;  // 不用硬件流控（RTS/CTS 那几根线）
	USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;  // 又能收又能发（全双工）
	USART_Init(USART1, &USART_InitStructure);                        // 提交串口配置
	
	// 6.对NVIC进行赋值：配置串口1中断优先级
	NVIC_InitStructure.NVIC_IRQChannel = USART1_IRQn;                    // 告诉 NVIC 这次配的是"串口1"的中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;            // 抢占优先级：数字越小越能打断别人
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;                   // 子优先级：抢占级相同时谁先响应
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;                      // 打开这个中断通道
	NVIC_Init(&NVIC_InitStructure);                                      // 提交中断配置
	
	USART_ITConfig(USART1,USART_IT_RXNE,ENABLE);	//接收到数据触发中断
	USART_Cmd(USART1,ENABLE);						//打开串口
}


/**
 * @brief 初始化 USART2（PA2-TX / PA3-RX），接蓝牙模块
 */
void USART2_Config(u32 Baud)
{
	// 1.定义GPIO、NVIC、USART结构体变量
	GPIO_InitTypeDef  GPIO_InitStructure;   // GPIO 配置"设置单"：规定 TX/RX 引脚怎么工作
	NVIC_InitTypeDef NVIC_InitStructure;    // 中断配置"设置单"：决定这个串口中断的优先级
	USART_InitTypeDef USART_InitStructure;  // 串口配置"设置单"：波特率、数据位、校验方式等
	
	// 2.打开GPIOA、USART2的时钟
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);   // 先给 USART2 外设上电（它在 APB1 总线上）
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);    // 再给 GPIOA 上电（PA2/PA3 在里面）
	
	// 3.对GPIO进行赋值：PA2(TX)、PA3(RX)
	GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_2|GPIO_Pin_3;   // 一次配两根脚：2 是发送 TX，3 是接收 RX
	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF;            // 复用模式：交给串口外设接管
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;       // 引脚翻转速度设最高
	GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;           // 推挽输出
	GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_NOPULL;        // 不接内部上下拉
	GPIO_Init(GPIOA, &GPIO_InitStructure);                   // 提交 GPIO 配置
	
	// 4.PA2与PA3复用为USART2
	GPIO_PinAFConfig(GPIOA, GPIO_PinSource2, GPIO_AF_USART2);   // 把 PA2 复用成 USART2 的发送脚 TX
	GPIO_PinAFConfig(GPIOA, GPIO_PinSource3, GPIO_AF_USART2);   // 把 PA3 复用成 USART2 的接收脚 RX
	
	// 5.对USART进行赋值
	USART_InitStructure.USART_BaudRate = Baud;                       // 波特率，和蓝牙模块要一致
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;      // 一帧 8 个数据位
	USART_InitStructure.USART_StopBits = USART_StopBits_1;           // 1 个停止位
	USART_InitStructure.USART_Parity = USART_Parity_No;              // 无校验
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;  // 不用硬件流控
	USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;  // 收发都要
	USART_Init(USART2, &USART_InitStructure);                        // 提交串口配置
	
	// 6.对NVIC进行赋值
	NVIC_InitStructure.NVIC_IRQChannel = USART2_IRQn;                    // 这次配的是"串口2"的中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;            // 抢占优先级
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;                   // 子优先级
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;                      // 打开这个中断通道
	NVIC_Init(&NVIC_InitStructure);                                      // 提交中断配置
	
	USART_ITConfig(USART2,USART_IT_RXNE,ENABLE);	//接收到数据触发中断
	USART_Cmd(USART2,ENABLE);						//打开串口
}


/**
 * @brief 初始化 USART3（PB10-TX / PB11-RX），接 ESP8266 WiFi 模块
 */
void USART3_Config(u32 Baud)
{
	// 1.定义GPIO、NVIC、USART结构体变量
	GPIO_InitTypeDef  GPIO_InitStructure;   // GPIO 配置"设置单"：规定 TX/RX 引脚怎么工作
	NVIC_InitTypeDef NVIC_InitStructure;    // 中断配置"设置单"：决定这个串口中断的优先级
	USART_InitTypeDef USART_InitStructure;  // 串口配置"设置单"：波特率、数据位、校验方式等
	
	// 2.打开GPIOB、USART3的时钟
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, ENABLE);   // 先给 USART3 外设上电（APB1 总线）
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);    // 再给 GPIOB 上电（PB10/PB11 在里面）
	
	// 3.对GPIO进行赋值：PB10(TX)、PB11(RX)
	GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_10|GPIO_Pin_11;  // 一次配两根脚：10 是发送 TX，11 是接收 RX
	GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF;             // 复用模式：交给串口外设接管
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;        // 引脚翻转速度设最高
	GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;            // 推挽输出
	GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_NOPULL;         // 不接内部上下拉
	GPIO_Init(GPIOB, &GPIO_InitStructure);                    // 提交 GPIO 配置
	
	// 4.PB10与PB11复用为USART3
	GPIO_PinAFConfig(GPIOB, GPIO_PinSource10, GPIO_AF_USART3);   // 把 PB10 复用成 USART3 的发送脚 TX
	GPIO_PinAFConfig(GPIOB, GPIO_PinSource11, GPIO_AF_USART3);   // 把 PB11 复用成 USART3 的接收脚 RX
	
	// 5.对USART进行赋值
	USART_InitStructure.USART_BaudRate = Baud;                       // 波特率，和 ESP8266 要一致
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;      // 一帧 8 个数据位
	USART_InitStructure.USART_StopBits = USART_StopBits_1;           // 1 个停止位
	USART_InitStructure.USART_Parity = USART_Parity_No;              // 无校验
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;  // 不用硬件流控
	USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;  // 收发都要
	USART_Init(USART3, &USART_InitStructure);                        // 提交串口配置
	
	// 6.对NVIC进行赋值
	NVIC_InitStructure.NVIC_IRQChannel = USART3_IRQn;                    // 这次配的是"串口3"的中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;            // 抢占优先级
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;                   // 子优先级
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;                      // 打开这个中断通道
	NVIC_Init(&NVIC_InitStructure);                                      // 提交中断配置
	
	USART_ITConfig(USART3,USART_IT_RXNE,ENABLE);	//接收到数据触发中断
	USART_Cmd(USART3,ENABLE);						//打开串口
}
