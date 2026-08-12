#include "bms_analysis.h"
#include "bms_power.h"

#define BMS_DBG_TAG "Analysis"

/* SOC 积分参数 */
#define BMS_SOC_CURRENT_OFFSET_A  0.0f      /* 电流偏移校准(A) */
#define BMS_SOC_CURRENT_DEADBAND_A  0.002f  /* 电流死区(A) */
/* SOC计算保护 */
#define BMS_SOC_MAX_DT_SEC  (BMS_PowerIsLightSleep() ? 1.5f : 0.5f)  /* 允许一次积分使用的最大时间间隔 */
#define BMS_SOC_MAX_DELTA_PERCENT   0.1f  /* 允许单次任务周期产生的最大SOC变化 */
/* 极化消除时间 */
#define BMS_SOC_POLARIZATION_TIME_SEC 5.0f
BMS_AnalysisDataTypedef BMS_AnalysisData =
{
    .CapacityRatedInit = BMS_BATTERY_CAPACITY_MA,
    .CapacityRatedChange = BMS_BATTERY_CAPACITY_MA,
    .SocMode    =   BMS_SOC_MODE_OCV,
};

static void BMS_AnalysisSimple(void);
static void BMS_AnalysisCalCap(void);
static void BMS_AnalysisSocCheck(float dt_sec);

static void BMS_AnalysisOcvToSoc(void);
static void BMS_AnalysisTempCal(void);
static void BMS_AnalysisAHToSOC(float dt_sec);


//uint32_t Count = 0;
/*
* 第一次进入安时积分，
* 使用最新OCV结果初始化积分起点。
*/
bool Flag = 0;

float  CapRate= 0.0;
float  SocRate = 0.0;

float PolarizationTimeSec = 400.0f;//极化电压恢复时间计数，初始化为400是为了防止上电进入极化消除时间判断成立的条件

/**
 * @brief 数据分析任务入口
 * @note 周期100ms运行
 *        读取AFE芯片状态标志
 *        AFE未就绪：只刷新时间戳，不执行SOC积分运算
 *        AFE就绪：计算两次任务间隔dt，执行电压解析、容量校准、SOC计算
 */
void BMS_AnalysisTaskEntry(void *pvParameters)
{
    TickType_t lastWakeTime;
    TickType_t lastIntegralTick;
    TickType_t currentTick;
    float      dt_sec;

    uint32_t taskPeriodMs;

    BMS_FaultStatusTypedef faultStatus;

    (void) pvParameters;

    lastWakeTime = xTaskGetTickCount();
    lastIntegralTick = lastWakeTime;

    while (1)
    {
        /* 获取故障状态，判断AFE采集是否初始化成功 */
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
             * AFE没有初始化就绪的时候不做电流积分
             * 同步刷新积分计时戳，防止AFE长时间等待之后产生过大dt，造成SOC突变
             */
            lastIntegralTick = currentTick;
        }
        // 任务周期选择，sleep-1s，运行-100ms
        taskPeriodMs = BMS_PowerIsLightSleep() ? 1000u : 100u;
        /* 根据系统工作模式选择任务周期 */
        vTaskDelayUntil(&lastWakeTime,pdMS_TO_TICKS(taskPeriodMs));
    }
}

/**
 * @brief 基础数据分析
 * @note 压差、平均单体电压、最大最小单体电压、实时功率计算
 */
static void BMS_AnalysisSimple(void)
{
    uint8_t i;
    //单体压差
    BMS_AnalysisData.MaxVoltageDifference =
    BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage - BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //平均单体电压
    for(i=0, BMS_AnalysisData.AverageVoltage = 0.0; i<BQ_CELL_NUM; i++)
    {
        BMS_AnalysisData.AverageVoltage += BMS_MonitorData.ProcessCellVoltage[i].CellVoltage;
    }
    BMS_AnalysisData.AverageVoltage /= BQ_CELL_NUM;

    //单体最高、最低电压
    BMS_AnalysisData.CellVoltMax = BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM-1].CellVoltage;
    BMS_AnalysisData.CellVoltMin = BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;

    //实时功率
    BMS_AnalysisData.PowerReal = BMS_MonitorData.BatteryVoltage * BMS_MonitorData.OutputCurrent;

    //BMS_INFO("压差 = %.4fV", BMS_AnalysisData.MaxVoltageDifference);
    //BMS_INFO("平均单体电压 = %.4fV", BMS_AnalysisData.AverageVoltage);
    //BMS_INFO("最高单体电压 = %.4fV", BMS_AnalysisData.CellVoltMax);
    //BMS_INFO("最低单体电压 = %.4fV", BMS_AnalysisData.CellVoltMin);
    //BMS_INFO("实时功率 = %.4fW", BMS_AnalysisData.PowerReal);
}

/**
 * @brief 电池容量温度校准入口
 * @note 根据当前电芯温度修正可用容量
 */
static void BMS_AnalysisCalCap(void)
{
    BMS_AnalysisTempCal();
}

/**
 * @brief 根据系统工作模式调度SOC估算方法
 * @note 充放电状态使用安时积分
 * @note 进入待机后先等待极化消除，随后允许OCV校准
 */
static void BMS_AnalysisSocCheck(float dt_sec)
{
    switch (BMS_GlobalParam.SysMode)
    {
        case BMS_MODE_CHARGE:
        case BMS_MODE_DISCHARGE:
        {
            /* 工作状态使用安时积分 */
            BMS_AnalysisData.SocMode = BMS_SOC_MODE_AH;
            if(PolarizationTimeSec != 0.0f) PolarizationTimeSec = 0.0f;
            if(Flag == false)
            {
                BMS_AnalysisData.CapacityRemainMAh = BMS_AnalysisData.CapacityRatedInit * BMS_AnalysisData.SOCOcv / 100.0f;
                BMS_AnalysisData.SOCAh = BMS_AnalysisData.SOCOcv;
                Flag = true;
            }
            BMS_AnalysisAHToSOC(dt_sec);
            break;
        }
        case BMS_MODE_STANDBY:
        case BMS_MODE_SLEEP:
        {
            PolarizationTimeSec += dt_sec;
            if(PolarizationTimeSec < BMS_SOC_POLARIZATION_TIME_SEC)
            {
                /*
                 * 刚进入待机，电压尚未稳定。
                 * 保持安时积分结果，不执行OCV。
                 */    
                BMS_AnalysisData.SocMode = BMS_SOC_MODE_POLARIZTION;
                BMS_AnalysisAHToSOC(dt_sec);          
            }
            else
            {

                /* 静置时间满足或者上电初始化为待机，允许OCV校准 */
                BMS_AnalysisData.SocMode = BMS_SOC_MODE_OCV;
                /* 消除第一次进入安时积分校验剩余容量的标志位 */
                if(Flag == true) Flag = false;
                BMS_AnalysisOcvToSoc();

            }
            break;
        }
        default:
            break;
    }

    //BMS_INFO("剩余容量%.4fAH",BMS_AnalysisData.CapacityRemain);
    //BMS_INFO("额定容量%.4fAH",BMS_AnalysisData.CapacityRated);
    //BMS_INFO("当前容量变化速率:%.7fmAH",CapRate);
    //BMS_INFO("当前SOC变化速率:%.7f%%/s",SocRate);
}

/**
 * @brief 开路电压查表获取初始SOC
 */
static void BMS_AnalysisOcvToSoc(void)
{
    //最低单体电压映射开路OC
    BMS_AnalysisData.SOCOcv = Com_BQ769_VolToSoc(BMS_MonitorData.ProcessCellVoltage[0].CellVoltage * 1000);
    BMS_AnalysisData.SOC = BMS_AnalysisData.SOCOcv;
    //BMS_INFO("低压开路OC = %.2f%%",BMS_AnalysisData.SOCMin);
}

/**
 * @brief 安时积分SOC运算
 * @note 任务周期100ms
 * @note 休眠模式采用OCV?SOC；充电、放电、带载运行开启安时积分
 * @note 流程逻辑：
Monitor采样
   ↓
取得温度和电流
   ↓
温度计算当前有效容量
   ↓
电流计算本周期充放电量
   ↓
充放电量换算成本周期SOC变化量
   ↓
累加到原来的SOC
   ↓
SOC限制在0%～100%
 */
static void BMS_AnalysisAHToSOC(float dt_sec)
{
    float correctedCurrentA;
    float deltaSoc; //表示本次任务周期产生的SOC变化量。
/* 时间间隔异常保护：
* 正常任务周期约0.1秒。
* 时间间隔异常时，当前电流不能代表整个间隔，
* 因此跳过本次积分。
*
dt_sec != dt_sec  → NaN
dt_sec <= 0       → 时间无效
dt_sec > 0.5秒    → 调度间隔异常
*/    
    if((dt_sec != dt_sec) || (dt_sec <= 0.0f) || (dt_sec > BMS_SOC_MAX_DT_SEC))
    {
        BMS_ERROR("SOC积分时间间隔异常:%.4fs",dt_sec);
        return;
    }
    //电流偏移补偿
    correctedCurrentA = BMS_MonitorData.OutputCurrent - BMS_SOC_CURRENT_OFFSET_A;
    //电流死区过滤
    if(correctedCurrentA >= -BMS_SOC_CURRENT_DEADBAND_A && correctedCurrentA <= BMS_SOC_CURRENT_DEADBAND_A)
    {
        correctedCurrentA = 0.0f;
    }

    /*
     * 当前电流单位A
     * ×1000转为mA
     * dt_sec / 3600 转为小时
     * CapRate单位 mAh
     */

    //容量变化量(mAh)，由本次采样周期内的实际电流积分得出
    CapRate = (correctedCurrentA * 1000.0f) * dt_sec/3600.0f;
/* SOC变化量异常保护：
NaN
等于0
小于0
超过初始额定容量
*/
    if((BMS_AnalysisData.CapacityRatedChange != BMS_AnalysisData.CapacityRatedChange) 
        || ( BMS_AnalysisData.CapacityRatedChange <= 0.0f) 
        || (BMS_AnalysisData.CapacityRatedChange > BMS_AnalysisData.CapacityRatedInit))
    {
        BMS_ERROR("容量变化量异常:%.4fmAh",BMS_AnalysisData.CapacityRatedChange);
        return;
    }                                                   

/*逻辑：
 * 温度下降
   ↓
CapacityRatedChange变小
   ↓
SOC不会立刻从50%跳到其他值
   ↓
之后相同放电量产生更大的deltaSoc
   ↓
低温下SOC下降得更快

温度变化不直接修改历史SOC
温度只影响当前及后续的SOC积分斜率
 */
    //计算本周期SOC变化量
    deltaSoc = CapRate / BMS_AnalysisData.CapacityRatedChange * 100.0f;
    /* deltaSoc异常保护 */
    if((deltaSoc != deltaSoc) || (deltaSoc > BMS_SOC_MAX_DELTA_PERCENT) || (deltaSoc < -BMS_SOC_MAX_DELTA_PERCENT))
    {
        BMS_ERROR("SOC单周期变化异常:%.4f%%",deltaSoc);
        return;
    }
    //计算SOC变化速率 %/s
    SocRate = correctedCurrentA * 1000.0f / 3600.0f / BMS_AnalysisData.CapacityRatedChange  * 100.0f;

    /**
     * 累加周期容量变化
     *
     * 电流A ×1000 = mA
     * dt_sec ÷3600 = 小时
     * 得到积分单位 mAh
     */
    //充电时电流>0，放电时电流<0
    BMS_AnalysisData.CapacityRemainMAh += CapRate;
    //SOC变化量累加
    BMS_AnalysisData.SOCAh += deltaSoc;

    //积分容量上下限钳位
    if(BMS_AnalysisData.CapacityRemainMAh > BMS_AnalysisData.CapacityRatedInit)
    {
        BMS_AnalysisData.CapacityRemainMAh = BMS_AnalysisData.CapacityRatedInit;
    }
    else if(BMS_AnalysisData.CapacityRemainMAh < 0.0f)
    {
        BMS_AnalysisData.CapacityRemainMAh = 0.0f;
    }
    //积分SOC上下限钳位
    if(BMS_AnalysisData.SOCAh > 100.0f)
    {
        BMS_AnalysisData.SOCAh = 100.0f;
    }
    else if(BMS_AnalysisData.SOCAh < 0.0f)
    {
        BMS_AnalysisData.SOCAh = 0.0f;
    }

    //安全检查通，将安时积分得到的SOC值赋给最终SOC
    BMS_AnalysisData.SOC = BMS_AnalysisData.SOCAh;
}

/**
 * @brief 电芯温度?可用容量校准
 */
static void BMS_AnalysisTempCal(void)
{
    static float LastTemp = 0;
    uint8_t Ratio;
    float RateTemp;
    //温度数值放大，分辨率℃
    float Temp = BMS_MonitorData.CellTemp[0];

    //温度变化超过1℃才执行一次容量校准
    if((Temp - LastTemp) >= 1.0f || (Temp - LastTemp) <= -1.0f)
    {
        LastTemp = Temp;
    }
    else
    {
        return;
    }

    //温度修正系数分级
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
    else if(Temp >= -20.0f && Temp < 0.0f)
    {
        Ratio = 4;
    }
    else
    {
        Ratio = 4; //低于?20℃档位
    }

    RateTemp = 1000.0f + (float)Ratio*(Temp - 25.0f);
    if(RateTemp > 1000.0f)
    {
        RateTemp = 1000.0f;
    }
    else if(RateTemp <= 0.0f)
    {
        /* 温度过低，容量修正无效，保留上一回的有效容量 */
        return;
    }
    
    //修正之后的实际可用容量 mAH
    BMS_AnalysisData.CapacityRatedChange = BMS_AnalysisData.CapacityRatedInit * RateTemp / 1000.0f;
}
