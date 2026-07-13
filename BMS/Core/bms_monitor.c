#include "bms_monitor.h"

#define BMS_DBG_TAG "Monitor"

// 全局参数结构体
BMS_GlobalParamTypedef BMS_GlobalParam =
{
    .SysMode = BMS_MODE_STANDBY,
    .Discharge = BMS_STATE_DISABLE,
    .Charge = BMS_STATE_DISABLE,
    .Balance = BMS_STATE_DISABLE,
};

// 采样周期定义 单位ms
#define UADATA_CELL_VOLTAGE_SAMPLE_PERIOD    250   // 单体电芯电压采样周期
#define UADATA_BATTERY_VOLTAGE_SAMPLE_PERIOD 250   // 总电池电压采样周期
#define UADATA_OUTPUT_CURRENT_SAMPLE_PERIOD  250   // 输出回路电流采样周期
#define UADATA_TEMPERATURE_SAMPLE_PERIOD     2000  // 温度采样周期

// 各采样计时计数器
static uint32_t count_cell_voltage = 0;
static uint32_t count_battery_voltage = 0;
static uint32_t count_output_current = 0;
static uint32_t count_temperature = 0;

//接收数据完成标志位 1=收到数据完成，0=未接收完成
//数据接收标志位   0:没有收到数据，空闲状态   1收到数据，就绪状态
//volatile bool ReceiveDateFlag = 0;

BMS_MonitorDataTypedef BMS_MonitorData = {0};

static void BMS_MonitorBattery(void);
static void BMS_MonitorSysMode(void);

// 电池监测任务入口函数
void BMS_BatteryMonitorTaskEntry(void *pvParaeters)
{
    BQ769x0_Init();
    while (1)
    {
        BMS_MonitorBattery();
        BMS_MonitorSysMode();
        vTaskDelay(1000);
    }
}

// 电池各类数据采样监测
static void BMS_MonitorBattery(void)
{
    // 单体电芯电压采样计时
    count_cell_voltage += 1000;  // 任务调度周期1000ms
    if(count_cell_voltage >= UADATA_CELL_VOLTAGE_SAMPLE_PERIOD)
    {
        count_cell_voltage = 0;
        BMS_HAL_MonitorGetAllCellVoltage();
    }
    // 总电池电压采样计时
    count_battery_voltage += 1000;
    if(count_battery_voltage >= UADATA_BATTERY_VOLTAGE_SAMPLE_PERIOD)
    {
        count_battery_voltage = 0;
        BMS_HAL_MonitorGetBatteryVoltage();
    }
    // 输出电流采样计时
    count_output_current += 1000;
    if(count_output_current >= UADATA_OUTPUT_CURRENT_SAMPLE_PERIOD)
    {
        count_output_current = 0;
        BMS_HAL_MonitorGetOutputCurrent();
    }
    // 温度采样计时
    count_temperature += 1000;
    if(count_temperature >= UADATA_TEMPERATURE_SAMPLE_PERIOD)
    {
        count_temperature = 0;
        BMS_HAL_MonitorGetTemperature();
    }

    // 调试打印（按需打开注释）
    // BMS_INFO("电芯原始电压: %.3fV %.3fV %.3fV %.3fV %.3fV",
    //     BQ769_SampleData.CellVoltage[0], BQ769_SampleData.CellVoltage[1],
    //     BQ769_SampleData.CellVoltage[2], BQ769_SampleData.CellVoltage[3],
    //     BQ769_SampleData.CellVoltage[4]);
    // BMS_INFO("电芯滤波电压: %.3fV %.3fV %.3fV %.3fV %.3fV",
    //     BMS_MonitorData.ProcessCellVoltage[0].CellVoltage, BMS_MonitorData.ProcessCellVoltage[1].CellVoltage,
    //     BMS_MonitorData.ProcessCellVoltage[2].CellVoltage, BMS_MonitorData.ProcessCellVoltage[3].CellVoltage,
    //     BMS_MonitorData.ProcessCellVoltage[4].CellVoltage);
    // BMS_INFO("总电压: %.3fV", BQ769_SampleData.BatteryVoltage);
    BMS_INFO("回路电流: %.5fA", BQ769_SampleData.OutputCurrent);
    // BMS_INFO("温度: %.3fC", BQ769_SampleData.TsxTemperature[0]);
}

/**
 * @brief 根据电流判定系统工作模式
 * @note  充电模式判定：电流 > 0.6A
 * @note  放电模式判定：电流 < -0.1A
 * @note  待机模式判定：电流处于 -0.01A ~ 0.2A 区间
 */
static void BMS_MonitorSysMode(void)
{
    // 记录上一次系统工作模式
    static BMS_SysModeTypedef SysModeFlag = BMS_MODE_NULL;

    // 放电模式
    if(BQ769_SampleData.OutputCurrent < -0.1f)
    {
        BMS_GlobalParam.SysMode = BMS_MODE_DISCHARGE;
        if(SysModeFlag != BMS_MODE_DISCHARGE)
        {
            SysModeFlag = BMS_MODE_DISCHARGE;
            BMS_INFO("系统模式切换为放电模式");
        }
    }
    else if (BQ769_SampleData.OutputCurrent > 0.6f)
    {
        // 充电模式
        BMS_GlobalParam.SysMode = BMS_MODE_CHARGE;
        if(SysModeFlag != BMS_MODE_CHARGE)
        {
            SysModeFlag = BMS_MODE_CHARGE;
            BMS_INFO("系统模式切换为充电模式");
        }
    }
    else if (BQ769_SampleData.OutputCurrent < 0.2f && BQ769_SampleData.OutputCurrent > -0.01f)
    {
        // 待机模式
        BMS_GlobalParam.SysMode = BMS_MODE_STANDBY;
        if(SysModeFlag != BMS_MODE_STANDBY)
        {
            SysModeFlag = BMS_MODE_STANDBY;
            BMS_INFO("系统模式切换为待机模式");
        }
    }
}
