#ifndef BMS_MONITOR_H
#define BMS_MONITOR_H

#include "bms_hal_monitor.h"
#include "FreeRTOS.h"
#include "task.h"
#include "Common_debug.h"
#include "bms_config.h"
#include "bms_hal_control.h"

/**
 * @brief ���ڵ�о���������ݽṹ��
 */
typedef struct 
{
    float CellVoltage;     // ��о��ѹ
    uint8_t CellNumber;    // ��о���
}BMS_ProcessCellDataTypedef;

/**
 * @brief BMS��������ܽṹ��
 */
typedef struct
{
    float CellTemp[BQ_TEM_NUM];             // ��о�¶�
    float TsxTemperature;                   // ���������¶�
    float BatteryVoltage;                   // ����ܵ�ѹ
    float OutputCurrent;                    // �������
    float PrimaryCellVoltage[BQ_CELL_NUM];  // ԭʼ��о��ѹ
    BMS_ProcessCellDataTypedef ProcessCellVoltage[BQ_CELL_NUM]; // �������о��ѹ
}BMS_MonitorDataTypedef;

// ȫ�ֱ�������
extern BMS_MonitorDataTypedef BMS_MonitorData;
extern BMS_GlobalParamTypedef BMS_GlobalParam;

// ��ؼ��������ں���
void BMS_BatteryMonitorTaskEntry(void *pvParameters);

#endif
