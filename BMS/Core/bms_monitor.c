#include "bms_monitor.h"
#include "bms_fault.h"
#include "bms_power.h"

#define BMS_DBG_TAG "Monitor"

// 全局参数结构体
BMS_GlobalParamTypedef BMS_GlobalParam =
{
    .SysMode = BMS_MODE_STANDBY,
    .Discharge = BMS_STATE_DISABLE,
    .Charge = BMS_STATE_DISABLE,
    .Balance = BMS_STATE_DISABLE,
};

/*正常模式采样周期 单位ms*/
#define UADATA_CELL_VOLTAGE_SAMPLE_PERIOD    250   // 单体电压采样周期
#define UADATA_BATTERY_VOLTAGE_SAMPLE_PERIOD 250   // 电池总电压采样周期
#define UADATA_OUTPUT_CURRENT_SAMPLE_PERIOD  250   // 输出回路电流采样周期
#define UADATA_TEMPERATURE_SAMPLE_PERIOD     2000  // 温度采样周期
#define BMS_MONITOR_TASK_PERIOD_MS           100u   // 电池监控任务周期
/* 睡眠模式采样周期 */
#define BMS_SLEEP_CELL_SAMPLE_PERIOD_MS       2000u
#define BMS_SLEEP_BATTERY_SAMPLE_PERIOD_MS    2000u
#define BMS_SLEEP_CURRENT_SAMPLE_PERIOD_MS    2000u
#define BMS_SLEEP_TEMPERATURE_PERIOD_MS       5000u

#define BMS_MODE_ENTER_CURRENT_A             0.010f //超过10mA：确认进入充电或放电
#define BMS_MODE_EXIT_CURRENT_A              0.005f //低于5mA：确认进入待机
#define BMS_MODE_CONFIRM_COUNT               5u     //5～10mA：保持上一次模式，避免来回抖动
                                                    //连续5次确认：5 × 100ms = 500ms


// 采样计时计数器
static uint32_t count_cell_voltage = 0;
static uint32_t count_battery_voltage = 0;
static uint32_t count_output_current = 0;
static uint32_t count_temperature = 0;

//采样完成标志位 1=采样完成，0=未采样
//数据接收标志位   0:未接收到数据，空闲状态   1接收到数据，忙碌状态
//volatile bool ReceiveDateFlag = 0;

BMS_MonitorDataTypedef BMS_MonitorData = {0};

static void BMS_MonitorBattery(void);
static void BMS_MonitorSysMode(void);

// 电池监控任务入口函数
void BMS_BatteryMonitorTaskEntry(void *pvParameters)
{
    BQ769X0_ResultTypedef initResult;

    (void)pvParameters;

/*@brief  AFE初始化流程
  *     写入AFE配置
            ↓
        读取并校验
            ↓
        校验失败？
        ┌──┴──┐
        是     否
        ↓      ↓
通知Fault失败   强制关闭双MOS
等待5秒          ↓
重新初始化       通知Fault成功
                  ↓
              进入正常任务 
*/
    do
    {
        BQ769x0_Init();
        initResult = BQ769x0_VerifyProtectionConfig();
        if(initResult == BQ_RESULT_OK)
        {
            initResult = BQ769x0_ForceBothMosOff();
        }
        BMS_FaultSetAfeReady(initResult);

        if(initResult != BQ_RESULT_OK)
        {
            BMS_ERROR("AFE初始化失败，错误码: %d", initResult);
            vTaskDelay(pdMS_TO_TICKS(5000u)); // 延时5秒后重试
        }
    }
    while(initResult != BQ_RESULT_OK);


    while (1)
    {
        BMS_MonitorBattery();
        BMS_MonitorSysMode();
        vTaskDelay(100);
    }
}

// 更新电池数据采样周期
static void BMS_MonitorBattery(void)
{
    uint32_t cellPeriod;
    uint32_t batteryPeriod;
    uint32_t currentPeriod;
    uint32_t temperaturePeriod;
    //1:识别采样周期
    if(BMS_PowerIsLightSleep())
    {
        cellPeriod = BMS_SLEEP_CELL_SAMPLE_PERIOD_MS;
        batteryPeriod = BMS_SLEEP_BATTERY_SAMPLE_PERIOD_MS;
        currentPeriod = BMS_SLEEP_CURRENT_SAMPLE_PERIOD_MS;
        temperaturePeriod = BMS_SLEEP_TEMPERATURE_PERIOD_MS;
    }
    else
    {
        cellPeriod = UADATA_CELL_VOLTAGE_SAMPLE_PERIOD;
        batteryPeriod = UADATA_BATTERY_VOLTAGE_SAMPLE_PERIOD;
        currentPeriod = UADATA_OUTPUT_CURRENT_SAMPLE_PERIOD;
        temperaturePeriod = UADATA_TEMPERATURE_SAMPLE_PERIOD;
    }
    // 单体电压采样计时
    count_cell_voltage  += BMS_MONITOR_TASK_PERIOD_MS;  // 任务周期为100ms
    if(count_cell_voltage  >= cellPeriod)
    {
        count_cell_voltage  = 0;
        BMS_HAL_MonitorGetAllCellVoltage();
    }
    // 电池总电压采样计时
    count_battery_voltage  += BMS_MONITOR_TASK_PERIOD_MS;
    if(count_battery_voltage  >= batteryPeriod)
    {
        count_battery_voltage  = 0;
        BMS_HAL_MonitorGetBatteryVoltage();
    }
    // 输出电流采样计时
    count_output_current  += BMS_MONITOR_TASK_PERIOD_MS;
    if(count_output_current  >= currentPeriod)
    {
        count_output_current  = 0;
        BMS_HAL_MonitorGetOutputCurrent();
    }
    // 温度采样计时
    count_temperature  += BMS_MONITOR_TASK_PERIOD_MS;
    if(count_temperature  >= temperaturePeriod)
    {
        count_temperature  = 0;
        BMS_HAL_MonitorGetTemperature();
    }

    // 测试打印，正式注释掉
     BMS_INFO("单体原始电压: %.3fV %.3fV %.3fV %.3fV %.3fV",
         BMS_MonitorData.PrimaryCellVoltage[0].CellVoltage, BMS_MonitorData.PrimaryCellVoltage[1].CellVoltage,
         BMS_MonitorData.PrimaryCellVoltage[2].CellVoltage, BMS_MonitorData.PrimaryCellVoltage[3].CellVoltage,
         BMS_MonitorData.PrimaryCellVoltage[4].CellVoltage);
     BMS_INFO("单体滤波电压: %.3fV %.3fV %.3fV %.3fV %.3fV",
         BMS_MonitorData.ProcessCellVoltage[0].CellVoltage, BMS_MonitorData.ProcessCellVoltage[1].CellVoltage,
         BMS_MonitorData.ProcessCellVoltage[2].CellVoltage, BMS_MonitorData.ProcessCellVoltage[3].CellVoltage,
         BMS_MonitorData.ProcessCellVoltage[4].CellVoltage);
     BMS_INFO("总电压: %.3fV", BMS_MonitorData.BatteryVoltage);
    BMS_INFO("回路电流: %.5fA", BMS_MonitorData.OutputCurrent);
     BMS_INFO("温度: %.3fC", BMS_MonitorData.CellTemp[0]);
}

/**
 * @brief 根据充放电MOS控制状态确定系统工作模式
 * @note  Charge使能：充电模式
 * @note  Discharge使能：放电模式
 * @note  两者关闭：待机模式
 */
static void BMS_MonitorSysMode(void)
{
    static BMS_SysModeTypedef SysModeFlag = BMS_MODE_NULL;
    if(BMS_PowerIsLightSleep())
    {
        BMS_GlobalParam.SysMode = BMS_MODE_SLEEP;
    }
    else if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
    {
        BMS_GlobalParam.SysMode = BMS_MODE_CHARGE;
    }
    else if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
    {
        BMS_GlobalParam.SysMode = BMS_MODE_DISCHARGE;
    }
    else if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
    {
        BMS_GlobalParam.SysMode = BMS_MODE_STANDBY;
    }
    else 
    {
        BMS_GlobalParam.SysMode = BMS_MODE_NULL;
    }

    if(SysModeFlag != BMS_GlobalParam.SysMode)
    {
        SysModeFlag = BMS_GlobalParam.SysMode;
        if(SysModeFlag == BMS_MODE_CHARGE)
            BMS_INFO("系统模式切换为充电模式");
        else if(SysModeFlag == BMS_MODE_DISCHARGE)
            BMS_INFO("系统模式切换为放电模式");
        else if(SysModeFlag == BMS_MODE_STANDBY)
            BMS_INFO("系统模式切换为待机模式");
        else if(SysModeFlag == BMS_MODE_SLEEP)
        {
        BMS_INFO("系统模式切换为轻睡模式");
        }
        else
            BMS_ERROR("未知系统模式");
    }

    // // 记录上一次系统工作模式
    // static BMS_SysModeTypedef SysModeFlag = BMS_MODE_NULL;

    // // 放电模式
    // if(BMS_MonitorData.OutputCurrent < -0.1f)
    // {
    //     BMS_GlobalParam.SysMode = BMS_MODE_DISCHARGE;
    //     if(SysModeFlag != BMS_MODE_DISCHARGE)
    //     {
    //         SysModeFlag = BMS_MODE_DISCHARGE;
    //         BMS_INFO("系统模式切换为放电模式");
    //     }
    // }
    // else if (BMS_MonitorData.OutputCurrent > 0.6f)
    // {
    //     // 充电模式
    //     BMS_GlobalParam.SysMode = BMS_MODE_CHARGE;
    //     if(SysModeFlag != BMS_MODE_CHARGE)
    //     {
    //         SysModeFlag = BMS_MODE_CHARGE;
    //         BMS_INFO("系统模式切换为充电模式");
    //     }
    // }
    // else if (BMS_MonitorData.OutputCurrent < 0.2f && BMS_MonitorData.OutputCurrent > -0.01f)
    // {
    //     // 待机模式
    //     BMS_GlobalParam.SysMode = BMS_MODE_STANDBY;
    //     if(SysModeFlag != BMS_MODE_STANDBY)
    //     {
    //         SysModeFlag = BMS_MODE_STANDBY;
    //         BMS_INFO("系统模式切换为待机模式");
    //     }
    // }
}
