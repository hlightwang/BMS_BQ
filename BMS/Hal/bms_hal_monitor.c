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
 * @note   SampleData:原始采样数据
 * @note   ProcessCellVoltage:排序处理后的数据
 */
void BMS_HAL_MonitorGetAllCellVoltage(void)
{
    // 原始数据由BQ769芯片读取，存放在BQ769_SampleData.CellVoltage数组内
    BQ769x0_GetAllCellVoltage();

    // 拷贝原始Cell数据到处理数组
    for(uint8_t i = 0; i < BQ_CELL_NUM; i++)
    {
        BMS_MonitorData.PrimaryCellVoltage[i] = BQ769_SampleData.CellVoltage[i];
        BMS_MonitorData.ProcessCellVoltage[i].CellVoltage = BQ769_SampleData.CellVoltage[i];
        BMS_MonitorData.ProcessCellVoltage[i].CellNumber = i;  // 记录原始电芯编号
    }

    // 通过冒泡排序完成电压从小到大排序
    BubbleSort(BMS_MonitorData.ProcessCellVoltage, BQ_CELL_NUM, sizeof(BMS_ProcessCellDataTypedef), compaer_cell);
}

/**
 * @brief  获取整包总电压
 */
void BMS_HAL_MonitorGetBatteryVoltage(void)
{
    BQ769_SampleData.BatteryVoltage = BQ769x0_GetBatteryVoltage();
}

/**
 * @brief  获取电芯温度
 */
void BMS_HAL_MonitorGetTemperature(void)
{
    BQ769_SampleData.TsxTemperature[0] = BQ769x0_GetTemperature();
}

/**
 * @brief  获取回路输出电流
 */
void BMS_HAL_MonitorGetOutputCurrent(void)
{
    BQ769_SampleData.OutputCurrent = BQ769x0_GetOutputCurrent();
}
