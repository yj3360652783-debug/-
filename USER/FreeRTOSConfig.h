/*
    FreeRTOS V9.0.0 - Copyright (C) 2016 Real Time Engineers Ltd.
    All rights reserved

    VISIT http://www.FreeRTOS.org TO ENSURE YOU ARE USING THE LATEST VERSION.

    This file is part of the FreeRTOS distribution.

    FreeRTOS is free software; you can redistribute it and/or modify it under
    the terms of the GNU General Public License (version 2) as published by the
    Free Software Foundation >>>> AND MODIFIED BY <<<< the FreeRTOS exception.

    ***************************************************************************
    >>!   NOTE: The modification to the GPL is included to allow you to     !<<
    >>!   distribute a combined work that includes FreeRTOS without being   !<<
    >>!   obliged to provide the source code for proprietary components     !<<
    >>!   outside of the FreeRTOS kernel.                                   !<<
    ***************************************************************************

    FreeRTOS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE.  Full license text is available on the following
    link: http://www.freertos.org/a00114.html

    ***************************************************************************
     *                                                                       *
     *    FreeRTOS provides completely free yet professionally developed,    *
     *    robust, strictly quality controlled, supported, and cross          *
     *    platform software that is more than just the market leader, it     *
     *    is the industry's de facto standard.                               *
     *                                                                       *
     *    Help yourself get started quickly while simultaneously helping     *
     *    to support the FreeRTOS project by purchasing a FreeRTOS           *
     *    tutorial book, reference manual, or both:                          *
     *    http://www.FreeRTOS.org/Documentation                              *
     *                                                                       *
    ***************************************************************************

    http://www.FreeRTOS.org/FAQHelp.html - Having a problem?  Start by reading
    the FAQ page "My application does not run, what could be wrong?".  Have you
    defined configASSERT()?

    http://www.FreeRTOS.org/support - In return for receiving this top quality
    embedded software for free we request you assist our global community by
    participating in the support forum.

    http://www.FreeRTOS.org/training - Investing in training allows your team to
    be as productive as possible as early as possible.  Now you can receive
    FreeRTOS training directly from Richard Barry, CEO of Real Time Engineers
    Ltd, and the world's leading authority on the world's leading RTOS.

    http://www.FreeRTOS.org/plus - A selection of FreeRTOS ecosystem products,
    including FreeRTOS+Trace - an indispensable productivity tool, a DOS
    compatible FAT file system, and our tiny thread aware UDP/IP stack.

    http://www.FreeRTOS.org/labs - Where new FreeRTOS products go to incubate.
    Come and try FreeRTOS+TCP, our new open source TCP/IP stack for FreeRTOS.

    http://www.OpenRTOS.com - Real Time Engineers ltd. license FreeRTOS to High
    Integrity Systems ltd. to sell under the OpenRTOS brand.  Low cost OpenRTOS
    licenses offer ticketed support, indemnification and commercial middleware.

    http://www.SafeRTOS.com - High Integrity Systems also provide a safety
    engineered and independently SIL3 certified version for use in safety and
    mission critical applications that require provable dependability.

    1 tab == 4 spaces!
*/


#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/*-----------------------------------------------------------
 * Application specific definitions.
 *
 * These definitions should be adjusted for your particular hardware and
 * application requirements.
 *
 * THESE PARAMETERS ARE DESCRIBED WITHIN THE 'CONFIGURATION' SECTION OF THE
 * FreeRTOS API DOCUMENTATION AVAILABLE ON THE FreeRTOS.org WEB SITE.
 *
 * See http://www.freertos.org/a00110.html.
 *----------------------------------------------------------*/

/* Ensure stdint is only used by the compiler, and not the assembler. */
#ifdef __CC_ARM
	#include <stdint.h>
	extern uint32_t SystemCoreClock;
#endif

/* ===================== 调度与时钟 ===================== */
/* 1=抢占式调度：高优先级任务就绪时会立即抢占低优先级任务（本工程必开） */
#define configUSE_PREEMPTION				1
#define configUSE_IDLE_HOOK					0   /* 空闲任务钩子：本工程不用 */
#define configUSE_TICK_HOOK					0   /* 节拍钩子：本工程不用 */

/* CPU 内核时钟，取自 system_stm32f4xx.c 的 SystemCoreClock（本工程 168MHz）。
 * SysTick 用它算出"每多少个时钟周期中断一次"，从而产生下面的节拍。 */
#define configCPU_CLOCK_HZ					( SystemCoreClock )

/* ★系统节拍频率★：1000Hz = 每秒 1000 次节拍 = 1ms 一个 tick。
 * 这是 vTaskDelay()/超时判断的最小时间单位。改这个值会改变整个系统的时间尺度，
 * 但毫秒与 tick 的换算宏（pdMS_TO_TICKS/MS_TO_TICKS）会自动适配。 */
#define configTICK_RATE_HZ					( ( TickType_t ) 1000 )

/* ===================== 任务与内存 ===================== */
#define configMAX_PRIORITIES				( 5 )   /* 可用优先级数量：0~4，数值越大优先级越高 */
#define configMINIMAL_STACK_SIZE			( ( unsigned short ) 130 )  /* 空闲任务栈深，单位 word（不是字节） */

/* FreeRTOS 动态内存堆总大小 75KB。xTaskCreate/xQueueCreate/互斥锁都从这里分配。
 * 启动时串口会打印"BOOT CHECK: heap free=xxx"，剩余太少说明有泄漏或栈给太大。 */
#define configTOTAL_HEAP_SIZE				( ( size_t ) ( 75 * 1024 ) )

#define configMAX_TASK_NAME_LEN				( 10 )  /* 任务名最大字符数（含结束符） */
#define configUSE_TRACE_FACILITY			1       /* 开启任务状态信息（调试用） */

/* 0=TickType_t 为 32 位（本工程）。若设 1 则为 16 位，最大只能延时 65535 tick。 */
#define configUSE_16_BIT_TICKS				0
#define configIDLE_SHOULD_YIELD				1       /* 同优先级下空闲任务主动让出 CPU */
#define configUSE_MUTEXES					1       /* 开启互斥锁（保护 VehicleData_t 等共享数据） */
#define configQUEUE_REGISTRY_SIZE			8       /* 队列注册表大小，便于调试查看队列 */

/* ===================== 健壮性钩子（可靠性关键） ===================== */
/* 栈溢出检测=2：任务切换时检查栈末尾魔数，能捕获绝大多数栈溢出；
 * 检测到后调用 main.c 的 vApplicationStackOverflowHook() 打印任务名并复位。 */
#define configCHECK_FOR_STACK_OVERFLOW		2
#define configUSE_RECURSIVE_MUTEXES			1

/* 内存分配失败钩子：堆耗尽时调用 main.c 的 vApplicationMallocFailedHook()，
 * 打印错误并复位，而不是静默返回 NULL 让系统进入半初始化状态。 */
#define configUSE_MALLOC_FAILED_HOOK		1

#define configUSE_APPLICATION_TASK_TAG		0
#define configUSE_COUNTING_SEMAPHORES		1
#define configGENERATE_RUN_TIME_STATS		0
#define configSUPPORT_DYNAMIC_ALLOCATION  	1   /* 支持动态创建任务/队列/信号量 */

/* Co-routine definitions. */
#define configUSE_CO_ROUTINES 		0
#define configMAX_CO_ROUTINE_PRIORITIES ( 2 )

/* Software timer definitions. */
#define configUSE_TIMERS				0
#define configTIMER_TASK_PRIORITY		( 2 )
#define configTIMER_QUEUE_LENGTH		10
#define configTIMER_TASK_STACK_DEPTH	( configMINIMAL_STACK_SIZE * 2 )

/* Set the following definitions to 1 to include the API function, or zero
to exclude the API function. */
#define INCLUDE_vTaskPrioritySet		1
#define INCLUDE_uxTaskPriorityGet		1
#define INCLUDE_vTaskDelete				1
#define INCLUDE_vTaskCleanUpResources	1
#define INCLUDE_vTaskSuspend			1
#define INCLUDE_vTaskDelayUntil			1
#define INCLUDE_vTaskDelay				1

/* Cortex-M specific definitions. */
#ifdef __NVIC_PRIO_BITS
	/* __BVIC_PRIO_BITS will be specified when CMSIS is being used. */
	#define configPRIO_BITS       		__NVIC_PRIO_BITS
#else
	#define configPRIO_BITS       		4        /* 15 priority levels */
#endif

/* The lowest interrupt priority that can be used in a call to a "set priority"
function. */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY			0xf

/* The highest interrupt priority that can be used by any interrupt service
routine that makes calls to interrupt safe FreeRTOS API functions.  DO NOT CALL
INTERRUPT SAFE FREERTOS API FUNCTIONS FROM ANY INTERRUPT THAT HAS A HIGHER
PRIORITY THAN THIS! (higher priorities are lower numeric values. */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY	5

/* Interrupt priorities used by the kernel port layer itself.  These are generic
to all Cortex-M ports, and do not rely on any particular library functions. */
#define configKERNEL_INTERRUPT_PRIORITY 		( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )
/* !!!! configMAX_SYSCALL_INTERRUPT_PRIORITY must not be set to zero !!!!
See http://www.FreeRTOS.org/RTOS-Cortex-M3-M4.html. */
#define configMAX_SYSCALL_INTERRUPT_PRIORITY 	( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )
	
/* Normal assert() semantics without relying on the provision of an assert.h
header file. */
#define configASSERT( x ) if( ( x ) == 0 ) { taskDISABLE_INTERRUPTS(); for( ;; ); }	
	
/* Definitions that map the FreeRTOS port interrupt handlers to their CMSIS
standard names. */
#define vPortSVCHandler SVC_Handler
#define xPortPendSVHandler PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */

