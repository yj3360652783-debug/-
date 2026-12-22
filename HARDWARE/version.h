#ifndef __VERSION_H
#define __VERSION_H

/**
 ******************************************************************************
 * @file    version.h
 * @brief   固件版本与交付元信息
 *
 * @note
 *   本文件集中管理版本字符串，避免版本号散落在 main.c / README / 文档中。
 *   每次功能变更后按语义化版本更新：
 *     MAJOR: 不兼容的数据模型或接口变更
 *     MINOR: 向后兼容的新功能
 *     PATCH: 缺陷修复与文档修正
 ******************************************************************************
 */

#define VEHICLE_FW_VERSION_MAJOR        1U
#define VEHICLE_FW_VERSION_MINOR        2U
#define VEHICLE_FW_VERSION_PATCH        2U

#define VEHICLE_FW_VERSION_STRING       "v1.2.2"
#define VEHICLE_FW_BUILD_DATE           "2026-12-18"
#define VEHICLE_FW_NAME                 "Vehicle Monitor"

#endif
