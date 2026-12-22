/**
  ******************************************************************************
  * @file    Project/STM32F4xx_StdPeriph_Templates/stm32f4xx_it.c 
  * @author  MCD Application Team
  * @version V1.4.0
  * @date    04-August-2014
  * @brief   Main Interrupt Service Routines.
  *          This file provides template for all exceptions handler and 
  *          peripherals interrupt service routine.
  ******************************************************************************
  * @attention
  *
  * <h2><center>&copy; COPYRIGHT 2014 STMicroelectronics</center></h2>
  *
  * Licensed under MCD-ST Liberty SW License Agreement V2, (the "License");
  * You may not use this file except in compliance with the License.
  * You may obtain a copy of the License at:
  *
  *        http://www.st.com/software_license_agreement_liberty_v2
  *
  * Unless required by applicable law or agreed to in writing, software 
  * distributed under the License is distributed on an "AS IS" BASIS, 
  * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  * See the License for the specific language governing permissions and
  * limitations under the License.
  *
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_it.h"

/** @addtogroup Template_Project
  * @{
  */

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

/******************************************************************************/
/*            Cortex-M4 处理器异常（Fault）处理函数                            */
/******************************************************************************/
/*
 * 说明：下面这些是 CPU 级的异常处理。它们由硬件在发生严重错误时自动调用，
 *       不是我们主动调用的。这几个函数统一采用"死循环 while(1)"处理，
 *       意思是：一旦发生这种错误，程序就地停住不再往下跑。
 *
 * 调试价值：如果板子突然"卡住、串口停止打印"，多半是进了某个 Fault 的死循环。
 *           用 J-Link 连上暂停 CPU，看 PC 停在哪个 Handler，就知道是哪种错误：
 *             - HardFault ：最常见的跑飞（非法地址、栈破坏、除零等）；
 *             - MemManage ：访问了没权限的内存（MPU 违规）；
 *             - BusFault  ：总线访问出错（访问不存在的地址/外设）；
 *             - UsageFault：未定义指令、非对齐访问等用法错误。
 *           注：本工程另有 IWDG 看门狗，程序卡在这些死循环后不会被喂狗，
 *               约 3 秒后会自动复位，实现"卡死后自恢复"。
 */

/**
  * @brief  NMI（不可屏蔽中断）处理，本工程未使用，空实现
  */
void NMI_Handler(void)
{
}

/**
  * @brief  HardFault（硬故障）处理：最严重的 CPU 异常，进入死循环
  * @note   触发后程序不再运行，等 IWDG 复位。调试时在此打断点可抓现场。
  */
void HardFault_Handler(void)
{
  while (1)
  {
  }
}

/**
  * @brief  MemManage（内存管理故障）：非法内存访问，进入死循环
  */
void MemManage_Handler(void)
{
  while (1)
  {
  }
}

/**
  * @brief  BusFault（总线故障）：总线访问错误，进入死循环
  */
void BusFault_Handler(void)
{
  while (1)
  {
  }
}

/**
  * @brief  UsageFault（用法故障）：非法指令/非对齐访问等，进入死循环
  */
void UsageFault_Handler(void)
{
  while (1)
  {
  }
}

/**
  * @brief  This function handles SVCall exception.
  * @param  None
  * @retval None
  */
//void SVC_Handler(void)
//{
//}

/**
  * @brief  This function handles Debug Monitor exception.
  * @param  None
  * @retval None
  */
void DebugMon_Handler(void)
{
}

/**
  * @brief  This function handles PendSVC exception.
  * @param  None
  * @retval None
  */
//void PendSV_Handler(void)
//{
//}

/**
  * @brief  This function handles SysTick Handler.
  * @param  None
  * @retval None
  */
//void SysTick_Handler(void)
//{

//}

/******************************************************************************/
/*                 STM32F4xx Peripherals Interrupt Handlers                   */
/*  Add here the Interrupt Handler for the used peripheral(s) (PPP), for the  */
/*  available peripheral interrupt handler's name please refer to the startup */
/*  file (startup_stm32f4xx.s).                                               */
/******************************************************************************/

/**
  * @brief  This function handles PPP interrupt request.
  * @param  None
  * @retval None
  */
/*void PPP_IRQHandler(void)
{
}*/

/**
  * @}
  */ 


/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
