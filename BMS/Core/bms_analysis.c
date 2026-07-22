#include "bms_analysis.h"

#define BMS_DBG_TAG "Analysis"

BMS_AnalysisDataTypedef BMS_AnalysisData =
{
    .CapacityRated_MA = BMS_BATTERY_CAPACITY_MA,
};

static void BMS_AnalysisSimple(void);
static void BMS_AnalysisCalCap(void);
static void BMS_AnalysisSocCheck(void);

static void BMS_AnalysisOcvToSoc(void);
static void BMS_AnalysisTempCal(void);
static void BMS_AnalysisAHToSOC(void);

uint8_t Count = 0;
bool Flag = 0;

float  CapRate= 0.0;
float  SocRate = 0.0;

//数据分析任务入口
void BMS_AnalysisTaskEntry(void *pvParaeters)
{
    while (1)
    {
        BMS_AnalysisSimple();
        BMS_AnalysisCalCap();
        BMS_AnalysisSocCheck();
        vTaskDelay(1000);
    }
}

/**
 * @brief 基础数据分析
 * @note 压差、平均电压、最大最小电芯电压实时计算
 */
static void BMS_AnalysisSimple(void)
{
    uint8_t i;
    //总压差
    BMS_AnalysisData.MaxVoltageDifference =
    BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage - BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //平均电芯电压
    for(i=0, BMS_AnalysisData.AverageVoltage = 0.0; i<BQ_CELL_NUM; i++)
    {
        BMS_AnalysisData.AverageVoltage += BMS_MonitorData.ProcessCellVoltage[i].CellVoltage;
    }
    BMS_AnalysisData.AverageVoltage /= BQ_CELL_NUM;

    //电芯最大、最小电压
    BMS_AnalysisData.CellVoltMax = BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage;
    BMS_AnalysisData.CellVoltMin = BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //实时功率
    BMS_AnalysisData.PowerReal = BQ769_SampleData.BatteryVoltage * BQ769_SampleData.OutputCurrent;

    //BMS_INFO("总压差 = %.4fV", BMS_AnalysisData.MaxVoltageDifference);
    //BMS_INFO("平均电压 = %.4fV", BMS_AnalysisData.AverageVoltage);
    //BMS_INFO("最高电压 = %.4fV", BMS_AnalysisData.CellVoltMax);
    //BMS_INFO("最低电压 = %.4fV", BMS_AnalysisData.CellVoltMin);
    //BMS_INFO("实时功率 = %.4fW", BMS_AnalysisData.PowerReal);
}

/**
 * @brief 容量温度校准
 * @note 仅实现温度容量校准
 */
static void BMS_AnalysisCalCap(void)
{
    BMS_AnalysisTempCal();
}

/**
 * @brief SOC计算总入口
 * @note 静置开路电压，动态安时积分
 */
static void BMS_AnalysisSocCheck(void)
{
    Count++;
    if(Count > 20)
    {
        BMS_AnalysisAHToSOC();
        BMS_INFO("安时积分SOC:%.4f",BMS_AnalysisData.SOC0);
    }
    else
    {
        BMS_AnalysisOcvToSoc();
        BMS_INFO("开路电压SOC:%.4f",BMS_AnalysisData.SOCMin);
    }
    //容量变化 mAH
    CapRate = (BQ769_SampleData.OutputCurrent * 1000.0) / 3600.0;
    //SOC变化率 %/s
    SocRate = CapRate / BMS_AnalysisData.CapacityRated_MA * 100.0;
    //BMS_INFO("剩余容量%.4fAH",BMS_AnalysisData.CapacityRemain);
    //BMS_INFO("额定容量%.4fAH",BMS_AnalysisData.CapacityRated);
    //BMS_INFO("当前容量变化速率:%.7fmAH",CapRate);
    //BMS_INFO("当前SOC变化率:%.7f%%/s",SocRate);
}

static void BMS_AnalysisOcvToSoc(void)
{
    //最低电芯电压映射开路SOC
    BMS_AnalysisData.SOCMin = Com_BQ769_VolToSoc(BMS_MonitorData.ProcessCellVoltage[0].CellVoltage * 1000);
    //BMS_INFO("低压开路SOC = %.2f%%",BMS_AnalysisData.SOCMin);
}

//温度容量校准
static void BMS_AnalysisTempCal(void)
{
    static float LastTemp = 0;
    uint8_t Ratio;
    uint16_t RateTemp;
    //采样值转为0.1℃精度
    float Temp = BMS_MonitorData.CellTemp[0] * 10;

    //判断温度变化超过1℃才执行一次校正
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
    else if(Temp >= -20.0f && Temp < 0.0f)  //原代码区间错误，<10改成<0
    {
        Ratio = 4;
    }
    else
    {
        Ratio = 4; //低于-20℃兜底
    }

    RateTemp = 1000 + Ratio*(Temp - 250)/10;

    //实际可用容量 mAH
    BMS_AnalysisData.CapacityReal = BMS_AnalysisData.CapacityRated_MA * RateTemp / 1000;
    //剩余容量 mAH
    BMS_AnalysisData.CapacityRemain = BMS_AnalysisData.CapacityReal * BMS_AnalysisData.SOCMin;
}

/**
 * @brief 安时积分SOC
 * @note 任务周期1s
 * @note 休眠模式使用开路OCV；充电/放电/工作状态使用安时积分
 */
//安时积分 任务周期1s
//sleep模式-> OCV计算       充电/放电/工作 -> 安时积分
static void BMS_AnalysisAHToSOC(void)
{
    if(Flag == 0)
    {
        //第一次初始化剩余容量
        BMS_AnalysisData.CapacityRemain = BMS_AnalysisData.CapacityRated_MA * BMS_AnalysisData.SOCMin;
        Flag = 1;
    }

    //放电电流Current<0，充电Current>0
    BMS_AnalysisData.CapacityRemain += CapRate;
    BMS_AnalysisData.SOC0 = BMS_AnalysisData.CapacityRemain / BMS_AnalysisData.CapacityRated_MA;
}
