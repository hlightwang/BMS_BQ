#include "bms_analysis.h"

#define BMS_DBG_TAG "Analysis"

BMS_AnalysisDataTypedef BMS_AnalysisData =
{
    .CapacityRated_MA = BMS_BATTERY_CAPACITY_MA,
};

static void BMS_AnalysisSimple(void);
static void BMS_AnalysisCalCap(void);
static void BMS_AnalysisSocCheck(float dt_sec);

static void BMS_AnalysisOcvToSoc(void);
static void BMS_AnalysisTempCal(void);
static void BMS_AnalysisAHToSOC(void);

uint32_t Count = 0;
bool Flag = 0;

float  CapRate= 0.0;
float  SocRate = 0.0;

/* 数据读取保护
每100ms唤醒
    ↓
读取AfeReady
    ↓
AfeReady=false？
 ┌──────┴──────┐
是             否
↓              ↓
不分析         计算真实dt
重置积分基准   执行数据分析和SOC积分
    └──────┬──────┘
           ↓
  vTaskDelayUntil保持100ms周期
*/
//数据分析任务入口
void BMS_AnalysisTaskEntry(void *pvParameters)
{
    TickType_t lastWakeTime;
    TickType_t lastIntegralTick;
    TickType_t currentTick;
    float      dt_sec;

    BMS_FaultStatusTypedef faultStatus;

    (void) pvParameters;

    lastWakeTime = xTaskGetTickCount();
    lastIntegralTick = lastWakeTime;

    while (1)
    {
        /* 读取Fault状态，判断AFE是否已经初始化成功 */
        BMS_FaultGetStatus(&faultStatus);
        currentTick = xTaskGetTickCount();
        if(faultStatus.AfeReady == true)
        {
            dt_sec = (float)(currentTick - lastIntegralTick) / (float)configTICK_RATE_HZ;
            lastIntegralTick = currentTick;

            BMS_AnalysisSimple();
            BMS_AnalysisCalCap();
            BMS_AnalysisSocCheck(dt_sec);            
        }
        else
        {
            /*
             * AFE未初始化成功时不进行数据分析。
             *
             * 同时重置积分时间基准，防止AFE恢复后把等待的5秒
             * 一次性作为dt_sec积分，造成SOC突然跳变。
             */
            lastIntegralTick = currentTick;
        }
        /*
         * 无论AFE是否准备好，任务仍保持100ms固定调度周期。
         */
        vTaskDelayUntil(&lastWakeTime,pdMS_TO_TICKS(100u));
    }
}

/**
 * @brief 简单数据分析
 * @note 压差、平均电压、最大最小单体电压实时计算
 */
static void BMS_AnalysisSimple(void)
{
    uint8_t i;
    //压差
    BMS_AnalysisData.MaxVoltageDifference =
    BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage - BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //平均单体电压
    for(i=0, BMS_AnalysisData.AverageVoltage = 0.0; i<BQ_CELL_NUM; i++)
    {
        BMS_AnalysisData.AverageVoltage += BMS_MonitorData.ProcessCellVoltage[i].CellVoltage;
    }
    BMS_AnalysisData.AverageVoltage /= BQ_CELL_NUM;

    //单体最大最小电压
    BMS_AnalysisData.CellVoltMax = BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage;
    BMS_AnalysisData.CellVoltMin = BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //实时功率
    BMS_AnalysisData.PowerReal = BQ769_SampleData.BatteryVoltage * BQ769_SampleData.OutputCurrent;

    //BMS_INFO("压差 = %.4fV", BMS_AnalysisData.MaxVoltageDifference);
    //BMS_INFO("平均电压 = %.4fV", BMS_AnalysisData.AverageVoltage);
    //BMS_INFO("最高电压 = %.4fV", BMS_AnalysisData.CellVoltMax);
    //BMS_INFO("最低电压 = %.4fV", BMS_AnalysisData.CellVoltMin);
    //BMS_INFO("实时功率 = %.4fW", BMS_AnalysisData.PowerReal);
}

/**
 * @brief 容量温度校准
 * @note 根据实际温度进行校准
 */
static void BMS_AnalysisCalCap(void)
{
    BMS_AnalysisTempCal();
}

/**
 * @brief SOC计算与校验
 * @note 根据开路电压和动态安时计算
 */
static void BMS_AnalysisSocCheck(float dt_sec)
{
    /*
     * 当前电流单位：A
     * 乘1000转换成mA
     * deltaTimeSecond/3600转换成小时
     * 最终CapRate单位：mAh
     */
    //容量变化mAH
    CapRate = (BQ769_SampleData.OutputCurrent * 1000.0f) * dt_sec/3600.0f;
    //SOC变化率 %/s
    SocRate = BQ769_SampleData.OutputCurrent * 1000.0f / 3600.0f / BMS_AnalysisData.CapacityRated_MA * 100.0f;
    Count++;
    if(Count > 200)
    {
        BMS_AnalysisAHToSOC();
        BMS_INFO("安时积分SOC:%.4f",BMS_AnalysisData.SOC0);
    }
    else
    {
        BMS_AnalysisOcvToSoc();
        BMS_INFO("开路电压SOC:%.4f",BMS_AnalysisData.SOCMin);
    }

    //BMS_INFO("剩余容量%.4fAH",BMS_AnalysisData.CapacityRemain);
    //BMS_INFO("额定容量%.4fAH",BMS_AnalysisData.CapacityRated);
    //BMS_INFO("当前容量变化速率:%.7fmAH",CapRate);
    //BMS_INFO("当前SOC变化率:%.7f%%/s",SocRate);
}

static void BMS_AnalysisOcvToSoc(void)
{
    //最低单体电压映射开路SOC
    BMS_AnalysisData.SOCMin = Com_BQ769_VolToSoc(BMS_MonitorData.ProcessCellVoltage[0].CellVoltage * 1000);
    //BMS_INFO("电压开路SOC = %.2f%%",BMS_AnalysisData.SOCMin);
}

//温度容量校准
static void BMS_AnalysisTempCal(void)
{
    static float LastTemp = 0;
    uint8_t Ratio;
    uint16_t RateTemp;
    //温度值转为0.1度精度
    float Temp = BMS_MonitorData.CellTemp[0] * 10;

    //判断温度变化超过1度则执行一次校准
    if((Temp - LastTemp)>1.0f || (Temp - LastTemp)<-1.0f)
    {
        LastTemp = Temp;
    }
    else
    {
        return;
    }

    //温度校准系数
    if(Temp >= 25.0f)
    {
        Ratio = 1;
    }
    else if (Temp >= 10.0f && Temp < 25.0f)
    {
        Ratio = 2;
    }
    else if (Temp >= 0.0f && Temp < 10.0f)
    {
        Ratio = 3;
    }
    else if(Temp >= -20.0f && Temp < 0.0f)  //原注释温度区间<10改为<0
    {
        Ratio = 4;
    }
    else
    {
        Ratio = 4; //低于-20度处理
    }

    RateTemp = 1000 + Ratio*(Temp - 250)/10;

    //实际可用容量 mAH
    BMS_AnalysisData.CapacityReal = BMS_AnalysisData.CapacityRated_MA * RateTemp / 1000;
    //剩余容量 mAH
    BMS_AnalysisData.CapacityRemain = BMS_AnalysisData.CapacityReal * BMS_AnalysisData.SOCMin;
}

/**
 * @brief 安时积分SOC
 * @note 调用周期1s
 * @note 休眠模式使用开路OCV，充电/放电/待机状态使用安时积分
 */
//安时积分 调用周期0.1s
//sleep模式-> OCV计算       充电/放电/待机 -> 安时积分
static void BMS_AnalysisAHToSOC(void)
{
    if(Flag == false)
    {
        //第一次初始化剩余容量
        BMS_AnalysisData.CapacityRemain = BMS_AnalysisData.CapacityRated_MA * BMS_AnalysisData.SOCMin;
        BMS_AnalysisData.SOC0 = BMS_AnalysisData.SOCMin;
        Flag = true;
    }
    /*
     * 计算本周期容量变化：
     *
     * 电流A × 1000 = mA
     * dt_sec ÷ 3600 = 小时
     * 最终单位为mAh
     */
    //放电时Current<0，充电时Current>0
    BMS_AnalysisData.CapacityRemain += CapRate;
    BMS_AnalysisData.SOC0 = BMS_AnalysisData.CapacityRemain / BMS_AnalysisData.CapacityRated_MA;
}
