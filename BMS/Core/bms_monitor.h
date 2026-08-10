#ifndef BMS_MONITOR_H
#define BMS_MONITOR_H

#include "bms_hal_monitor.h"
#include "FreeRTOS.h"
#include "task.h"
#include "Common_debug.h"
#include "bms_config.h"
#include "bms_hal_control.h"

/**
 * @brief 处理之后的单体电芯电压数据结构体
 */
typedef struct 
{
    float CellVoltage;     // 单体电芯电压
    uint8_t CellNumber;    // 电芯编号
}BMS_ProcessCellDataTypedef;

/**
 * @brief BMS所有监测采集数据结构体
 */
typedef struct
{
    float CellTemp[BQ_TEM_NUM];             // 电芯NTC温度
    float TsxTemperature;                   // BQ采样芯片内部温度
    float BatteryVoltage;                   // 电池包总电压
    float OutputCurrent;                    // 电池输出回路电流
    float PrimaryCellVoltage[BQ_CELL_NUM];  // 硬件读取到的原始单体电压
    BMS_ProcessCellDataTypedef ProcessCellVoltage[BQ_CELL_NUM]; // 按电压从低到高排序后的单体电压及原始编号
}BMS_MonitorDataTypedef;

// 全局外部变量声明
extern BMS_MonitorDataTypedef BMS_MonitorData;
extern BMS_GlobalParamTypedef BMS_GlobalParam;

// 电池监测任务入口函数
void BMS_BatteryMonitorTaskEntry(void *pvParameters);

#endif
