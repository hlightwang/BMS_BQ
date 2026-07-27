#ifndef BMS_MONITOR_H
#define BMS_MONITOR_H

#include "bms_hal_monitor.h"
#include "FreeRTOS.h"
#include "task.h"
#include "Common_debug.h"
#include "bms_config.h"
#include "bms_hal_control.h"

/**
 * @brief 处理单体电压数据结构体
 */
typedef struct 
{
    float CellVoltage;     // 单体电压
    uint8_t CellNumber;    // 单体编号
}BMS_ProcessCellDataTypedef;

/**
 * @brief BMS监控数据结构体
 */
typedef struct
{
    float CellTemp[BQ_TEM_NUM];             // 单体温度
    float TsxTemperature;                   // 采样芯片温度
    float BatteryVoltage;                   // 电池总电压
    float OutputCurrent;                    // 输出电流
    float PrimaryCellVoltage[BQ_CELL_NUM];  // 原始单体电压
    BMS_ProcessCellDataTypedef ProcessCellVoltage[BQ_CELL_NUM]; // 处理后单体电压
}BMS_MonitorDataTypedef;

// 全局变量声明
extern BMS_MonitorDataTypedef BMS_MonitorData;
extern BMS_GlobalParamTypedef BMS_GlobalParam;

// 电池监控任务入口函数
void BMS_BatteryMonitorTaskEntry(void *pvParameters);

#endif
