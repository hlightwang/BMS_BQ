#include "bms_hal_monitor.h"

// 电芯电压排序比较函数，将电芯电压从小到大排序 low -> high
// 返回值：e1电压 > e2电压 返回1，否则返回0
static int compaer_cell(void *e1, void *e2)
{
    float temp1, temp2;

    temp1 = (*(BMS_ProcessCellDataTypedef *)e1).CellVoltage;
    temp2 = (*(BMS_ProcessCellDataTypedef *)e2).CellVoltage;

    if(temp1 > temp2)
    {
        return 1;
    }
    return 0;
}

/**
 * @brief  获取全部单体电芯电压
 * @note PrimaryCellVoltage:按物理编号保存的单体电压
 * @note ProcessCellVoltage:按电压从低到高排序的数据
 */
void BMS_HAL_MonitorGetAllCellVoltage(void)
{
    uint8_t i;
    float cellVoltage[BQ_CELL_NUM];
    if(BQ769x0_GetAllCellVoltage(cellVoltage) != BQ_RESULT_OK)
    {
        // 读取失败，不修改旧的有效数据
        return;
    }
    for(i = 0u; i < BQ_CELL_NUM; i++)
    {
        BMS_MonitorData.PrimaryCellVoltage[i] = cellVoltage[i];
        BMS_MonitorData.ProcessCellVoltage[i].CellVoltage = cellVoltage[i];
        BMS_MonitorData.ProcessCellVoltage[i].CellNumber = i;
    }
    BubbleSort(BMS_MonitorData.ProcessCellVoltage,BQ_CELL_NUM,sizeof(BMS_ProcessCellDataTypedef),compaer_cell);
}
/**
 * @brief  获取整包总电压
 */
void BMS_HAL_MonitorGetBatteryVoltage(void)
{
    float batteryVoltage;

    if(BQ769x0_GetBatteryVoltage(&batteryVoltage) == BQ_RESULT_OK)
    {
        BMS_MonitorData.BatteryVoltage = batteryVoltage;
    }
}
/**
 * @brief  获取电芯温度
 */
void BMS_HAL_MonitorGetTemperature(void)
{
    float temperature;

    if(BQ769x0_GetTemperature(&temperature) == BQ_RESULT_OK)
    {
        BMS_MonitorData.CellTemp[0] = temperature;
    }
}
/**
 * @brief  获取回路输出电流
 */
void BMS_HAL_MonitorGetOutputCurrent(void)
{
    float outputCurrent;

    if(BQ769x0_GetOutputCurrent(&outputCurrent) == BQ_RESULT_OK)
    {
        BMS_MonitorData.OutputCurrent = outputCurrent;
    }
}
