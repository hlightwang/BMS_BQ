#include "Application.h"
#include "bms_info.h"
#include "bms_fault.h"
#include "bms_power.h"

// 电池SOC
float bat_soc = 0;

// 电芯电压采集任务
void Cell_task(void *pvParameters);
#define CELL_TASK_STACK_SIZE 128
#define CELL_TASK_PRIORITY 4
TaskHandle_t xCellTaskHandle;

// 温度采集任务
void Temp_task(void *pvParameters);
#define TEMP_TASK_STACK_SIZE 128
#define TEMP_TASK_PRIORITY 3
TaskHandle_t xTempTaskHandle;

// 数据分析任务
void BMS_AnalysisTaskEntry(void *pvParameters);
#define ANALYSIS_TASK_STACK_SIZE 128
#define ANALYSIS_TASK_PRIORITY 2
TaskHandle_t xAnalysisTaskHandle;

// 电池监控任务
void BMS_BatteryMonitorTaskEntry(void *pvParameters);
#define BatteryMonitor_task_STACK_SIZE 128
#define BatteryMonitor_task_TASK_PRIORITY 2
TaskHandle_t xBatteryMonitorTaskHandle;

// 能量管理任务
void BMS_EnergyManageTaskEntry(void *pvParameters);
#define EnergyManage_task_STACK_SIZE 128
#define EnergyManage_task_TASK_PRIORITY 2
TaskHandle_t xEnergyManageTaskHandle;

// 故障管理任务
#define BMS_FAULT_TASK_STACK_SIZE 256
#define BMS_FAULT_TASK_PRIORITY   3
TaskHandle_t xFaultTaskHandle;

// 均衡定时器
void BMS_BlanceTimerEntry(TimerHandle_t xTimer);
TimerHandle_t pTimerBalance;

#define BMS_InfoSend_STACK_SIZE  128
#define BMS_InfoSend_PRIORITY    1
TaskHandle_t xInfoSendTaskHandle;
void BMS_InfoSendTaskEntry(void *pvParameters);

void App_freeRtos_Start(void)
{
    BMS_FaultInit();

    // // 电芯电压采集任务
    // xTaskCreate(Cell_task, "Cell_task", CELL_TASK_STACK_SIZE, NULL, CELL_TASK_PRIORITY, &xCellTaskHandle);
    // // 温度采集任务
    // xTaskCreate(Temp_task, "Temp_task", TEMP_TASK_STACK_SIZE, NULL, TEMP_TASK_PRIORITY, &xTempTaskHandle);
    // // 计算SOC任务
    // xTaskCreate(BMS_AnalysisTaskEntry, "BMS_AnalysisTask", ANALYSIS_TASK_STACK_SIZE, NULL, ANALYSIS_TASK_PRIORITY, &xAnalysisTaskHandle);
    // 电池监控任务
    xTaskCreate(BMS_BatteryMonitorTaskEntry, "BMS_BatteryMonitorTask", BatteryMonitor_task_STACK_SIZE, NULL, BatteryMonitor_task_TASK_PRIORITY, &xBatteryMonitorTaskHandle);
    xTaskCreate(BMS_FaultTaskEntry, "BMS_FaultTask", BMS_FAULT_TASK_STACK_SIZE, NULL, BMS_FAULT_TASK_PRIORITY, &xFaultTaskHandle);
    xTaskCreate(BMS_AnalysisTaskEntry, "BMS_AnalysisTask", ANALYSIS_TASK_STACK_SIZE, NULL, ANALYSIS_TASK_PRIORITY, &xAnalysisTaskHandle);
    // 能量管理任务
    xTaskCreate(BMS_EnergyManageTaskEntry, "BMS_EnergyManageTask", EnergyManage_task_STACK_SIZE, NULL, EnergyManage_task_TASK_PRIORITY, &xEnergyManageTaskHandle);
    xTaskCreate(BMS_InfoSendTaskEntry, "BMS_InfoSendTask", BMS_InfoSend_STACK_SIZE, NULL, BMS_InfoSend_PRIORITY, &xInfoSendTaskHandle);
    pTimerBalance = xTimerCreate("BMS_EnergyTimer", pdMS_TO_TICKS(1000), pdFALSE, NULL, BMS_BlanceTimerEntry);
    vTaskStartScheduler();
}

// 电芯电压采集任务
void Cell_task(void *pvParameters)
{
    
    BQ769x0_Init();
    // 测试I2C通信设备
    printf("=== I2C通信测试 ===\r\n");
    static int init_count = 0;

    init_count++;
    printf("=== Cell_task第%d次初始化 ===\r\n", init_count);  // 应该只打印一次

    // 测试写一个寄存器
    if(BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x01) == 0) {
        printf("I2C写入成功\r\n");
    } else {
        printf("I2C写入失败\r\n");
    }

    // 读取同一寄存器
    uint8_t test_data;
    if(BQ769x0_ReadReg(BQ_SYS_CTRL1, &test_data) == 0) {
        printf("读取SYS_CTRL1: 0x%02X\r\n", test_data);
    } else {
        printf("I2C读取失败\r\n");
    }

    while (1)
    {
        // 读取5节电芯电压
        BMS_HAL_MonitorGetAllCellVoltage();
        // 读取电池总电压
        BMS_HAL_MonitorGetBatteryVoltage();
        // 读取输出电流
        BMS_HAL_MonitorGetOutputCurrent();

        vTaskDelay(1000);
    }
}

// 温度采集任务
void Temp_task(void *pvParameters)
{
    while (1)
    {
        // 读取电池温度
        BMS_HAL_MonitorGetTemperature();
        vTaskDelay(1000);
    }
}

// 计算SOC任务
void Soc_task(void *pvParameters)
{
    while (1)
    {
        float sum_soc = 0;
        for (uint8_t i = 0; i < 5; i++)
        {
            sum_soc += Com_BQ769_VolToSoc(BMS_MonitorData.PrimaryCellVoltage[i] * 1000.0f);
        }
        bat_soc = sum_soc / 5;
        printf("bat_soc = %.2f\r\n", bat_soc);
        vTaskDelay(1000);
    }
}

void BMS_InfoSendTaskEntry(void *pvParameters)
{
    uint32_t periodMs;

    (void)pvParameters;

    // 等待其他任务初始化完成
    vTaskDelay(pdMS_TO_TICKS(2000u));  
    while (1)
    {
        BMS_INFO_SendData();
        periodMs = BMS_PowerIsLightSleep() ? 5000u : 500u;
        vTaskDelay(pdMS_TO_TICKS(periodMs));  
    }
}

void vApplicationIdleHook(void)
{
    if(BMS_PowerIsLightSleep())
    {
        /*
         * 清除SLEEPDEEP，保证只是普通Sleep，
         * 不会进入STOP或Standby。
         */        
        SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;

        __DSB();
        __WFI();
        __ISB();
    }
}
