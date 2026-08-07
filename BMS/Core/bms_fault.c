#include "bms_fault.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "bms_hal_control.h"
#include "bms_energy.h"
#include "bms_monitor.h"

#define BMS_DBG_TAG "Fault"

/* 保护动作计算结果 */
typedef struct
{
    bool CloseCharge;
    bool CloseDischarge;
    bool StopBalance;
} BMS_FaultActionTypedef;

typedef struct
{
    /*以下变量为公开对外接口*/
    BMS_FaultStatusTypedef Status;

    /*
     * 以下变量为内部不公开
     * ClearRequest:只是用来记录要清除的故障，不会立马清除
     * Fault任务还会检查：
     *         负载是否移除
     *         电流是否接近0
     *         是否连续安全5秒
     */
    BMS_FaultBitmapTypedef ClearRequest;//ClearRequest是故障清除请求位图，用来记录上层希望清除哪些故障。

    bool AfeInitAttempted;// Monitor是否至少完成过一次AFE初始化尝试

    /*
     * 分别记录不同故障从什么时候开始满足恢复条件。
     * 例如：
     * 电芯电压降到4.10V
     *    ↓
     * 记录OvReleaseStart
     *    ↓
     * 连续保持5秒
          ↓
     * 清除BQ的OV状态位
     */
    TickType_t OvReleaseStart;//OV恢复计时的开始时刻
    TickType_t UvReleaseStart;
    TickType_t OcdReleaseStart;
    TickType_t ScdReleaseStart;
    TickType_t DeviceReleaseStart;
    TickType_t CommReleaseStart;

    bool OvReleaseTiming;//是否正在进行OV恢复计时
    bool UvReleaseTiming;
    bool OcdReleaseTiming;
    bool ScdReleaseTiming;
    bool DeviceReleaseTiming;
    bool CommReleaseTiming;

    /*
     * 一次通信周期内可能先出现I2C错误、后出现CRC错误。
     * PendingCommFaults用于保留连续失败期间出现过的所有错误类型，
     * 达到阈值后一次性写入活动故障和锁存故障。
     */
    BMS_FaultBitmapTypedef PendingCommFaults;

} BMS_FaultContextTypedef;

static BMS_FaultContextTypedef BMS_FaultContext;

static SemaphoreHandle_t BMS_FaultMutex;        // 保护BMS_FaultContext的互斥锁

/* 静态函数声明 */
// 100ms周期轮询函数
static void BMS_FaultPoll(void);              

// 将BQ76920的SYS_STAT寄存器解析为BMS_FaultBitmapTypedef位图
static BMS_FaultBitmapTypedef BMS_FaultParseSysStat(uint8_t sysStat);   

// 处理BQ76920通信结果，更新故障状态               
static void BMS_FaultHandleCommResult(BQ769X0_ResultTypedef result);

// 根据已经成功读取到的SYS_CTRL2寄存器值，同步充电MOS和放电MOS的真实状态。
static void BMS_FaultUpdateMosState(uint8_t sysCtrl2);

// 根据AFE是否就绪和当前活动故障位图，重新计算系统是否允许充电、放电和均衡。
static void BMS_FaultUpdatePermission(void);

// 根据当前活动故障位图，计算当前最高故障等级，并保存到FaultLevel
static BMS_FaultLevelTypedef BMS_FaultCalculateLevel(BMS_FaultBitmapTypedef faults);

// 把32位故障图转换成比较容易执行的动作结构体
static BMS_FaultActionTypedef BMS_FaultBuildAction(BMS_FaultBitmapTypedef faults);

// 通过故障动作结构体来执行硬件层面的保护措施
static void BMS_FaultApplyProtection(const BMS_FaultActionTypedef *action);

static BQ769X0_ResultTypedef BMS_FaultCloseMos(BMS_MosChannelTypedef channel);

// 强制关闭双MOS并读回确认
static void BMS_FaultForceSafeOff(void);

// 处理各类故障的安全恢复和锁存清除
static void BMS_FaultProcessRecovery(void);

static void BMS_FaultRecordControlFailure(BMS_MosChannelTypedef channel,BQ769X0_ResultTypedef result);
// 判断所有有效电芯是否都低于指定电压
static bool BMS_FaultAllCellsAtOrBelow(float limit);

static bool BMS_FaultAllCellsAtOrAbove(float limit);
// 判断短路/过流后的外部负载是否已经移除
static bool BMS_FaultLoadRemoved(void);

// 判断恢复条件是否连续保持到规定时间
static bool BMS_FaultReleaseElapsed(bool condition,bool *timing,TickType_t *start);

// 对SYS_STAT执行写1清除，state寄存器为W1C寄存器
static bool BMS_FaultClearSysStatBit(uint8_t mask);

/* 初始化函数 */
void BMS_FaultInit(void)
{
    /*保存原来的句柄，防止误调初始化函数，照成锁句柄重定向*/
    //第一次上电时 MS_FaultMutex = oldMutex = NULL
    SemaphoreHandle_t oldMutex = BMS_FaultMutex;

    //结构体清零
    memset(&BMS_FaultContext,0,sizeof(BMS_FaultContext));

    /* 初始化位图 
    *当前故障：初始化未完成
    *历史故障：暂无
    *故障等级：严重
    *CHG状态：未知
    *DSG状态：未知
    *允许充电：否
    *允许放电：否
    *允许均衡：否
    *AFE可信：否
    *最近通信：还没有有效结果
    */
   /*
    * Fault模块已经启动，但AFE还没有完成初始化确认。
    * INIT先作为当前活动状态，不作为已经发生的历史故障。
    */
    //Fault模块已经启动,但BQ76920尚未完成初始化确认,系统目前不能按正常状态运行
    BMS_FaultContext.Status.ActiveFaults        =   BMS_FAULT_INIT;
    BMS_FaultContext.Status.LatchedFaults       =   BMS_FAULT_NONE;
    //初始故障等级设为严重
    BMS_FaultContext.Status.FaultLevel          =   BMS_FAULT_LEVEL_CRITICAL;

    BMS_FaultContext.Status.ChargeMosState      =   BMS_MOS_STATE_UNKNOWN;

    BMS_FaultContext.Status.DischargeMosState   =   BMS_MOS_STATE_UNKNOWN;

    BMS_FaultContext.Status.ChargeAllowed = false;
    BMS_FaultContext.Status.DischargeAllowed = false;
    BMS_FaultContext.Status.BalanceAllowed = false;
    BMS_FaultContext.Status.AfeReady = false;
    //最近通信结果设为非法参数
    BMS_FaultContext.Status.LastCommResult      =    BQ_RESULT_INVALID_ARG;

    /*
     * 正常启动只初始化一次。保留已有mutex可以避免误调用两次时
     * 丢失旧句柄；首次调用时才创建。
     */
    if(oldMutex == NULL)
    {
        BMS_FaultMutex = xSemaphoreCreateMutex();
    }
    else
    {
        BMS_FaultMutex = oldMutex;
    }
}

/**
 * AFE初始化完成后调用
 * @brief  设置AFE初始化结果
 * @param  initResult: AFE初始化结果
 * @note   必须在AFE初始化完成后调用此函数，告知故障模块AFE是否正常工作。
 *         如果AFE初始化失败，故障模块将禁止充放电和均衡操作。
 */
//在monitor中初始化AFE后调用这个函数，负责验证AFE初始化是否正确
//逻辑是读出AFE寄存器值，比较是否和预期写入一样。
//如果一样，将信息同步到Fault模块，将AFE可信状态设为true
void BMS_FaultSetAfeReady(BQ769X0_ResultTypedef initResult)
{
    if(BMS_FaultMutex == NULL)
    {
        return;
    }

    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);

    /* Monitor已经完成至少一次AFE初始化流程，并上报了本次结果。 */
    BMS_FaultContext.AfeInitAttempted = true;

/*
 * 将初始化结果交给统一通信结果处理函数：
 * 1. 更新LastCommResult；
 * 2. 统计I2C和CRC错误；
 * 3. 更新连续失败/成功次数；
 * 4. 必要时建立正式通信故障。
 */
    BMS_FaultHandleCommResult(initResult);

    if(initResult == BQ_RESULT_OK)
    {
        //解除Init内的故障管理参数初始化
        BMS_FaultContext.Status.AfeReady = true;//AFE可信状态设为true

        /*
        * AFE已经恢复正常，因此清除当前INIT故障。
        * 不清除LatchedFaults，保留曾经初始化失败的历史。
        */
        BMS_FaultContext.Status.ActiveFaults  &= ~BMS_FAULT_INIT;

        /*
         * Monitor只有在保护参数校验和双MOS关闭读回都成功后，
         * 才传入BQ_RESULT_OK，因此这里可以把真实状态确认为OFF。
         */
        /*
            具体流程：
            BQ769x0_VerifyProtectionConfig()
              ↓ 成功
            BQ769x0_ForceBothMosOff()
              ↓ 写寄存器并读回确认成功
            BMS_FaultSetAfeReady(BQ_RESULT_OK)
              ↓
            软件状态同步为 OFF / DISABLE
        */
        BMS_FaultContext.Status.ChargeMosState      = BMS_MOS_STATE_OFF;
        BMS_FaultContext.Status.DischargeMosState   = BMS_MOS_STATE_OFF;
        BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
        BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;
    }
    else
    {
        BMS_FaultContext.Status.AfeReady = false;

        BMS_FaultContext.Status.ActiveFaults |=
            BMS_FAULT_INIT;

        BMS_FaultContext.Status.LatchedFaults |=
            BMS_FAULT_INIT;
    }

    BMS_FaultUpdatePermission();
    BMS_FaultContext.Status.FaultLevel =BMS_FaultCalculateLevel(BMS_FaultContext.Status.ActiveFaults);

    xSemaphoreGive(BMS_FaultMutex);
}

/**
 * @brief 记录Energy模块发生的均衡控制失败
 * @param result 均衡控制返回结果
 * @note  本函数只建立故障并关闭操作许可，
 *        实际均衡关断由Fault任务统一执行。
 */
void BMS_FaultReportBalanceFailure(BQ769X0_ResultTypedef result)
{
    BMS_FaultBitmapTypedef fault;
    if((result == BQ_RESULT_OK) || (BMS_FaultMutex == NULL))
    {
        return;
    }

    //均衡控制结果已经不可信
    fault = BMS_FAULT_BALANCE_CONTROL;

    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);

    if(result == BQ_RESULT_I2C_ERROR)
    {
        fault |= BMS_FAULT_COMM_I2C;
        BMS_FaultContext.Status.TotalI2cErrors++;
    }
    else if(result == BQ_RESULT_CRC_ERROR)
    {
        fault |= BMS_FAULT_COMM_CRC;
        BMS_FaultContext.Status.TotalCrcErrors++;
    }
    else
    {
        fault |= BMS_FAULT_CONTROL_VERIFY;
    }

    BMS_FaultContext.Status.LastCommResult = result;
    BMS_FaultContext.Status.CommRecoverCount = 0u;

    BMS_FaultContext.Status.ActiveFaults |= fault;
    BMS_FaultContext.Status.LatchedFaults |= fault;

    BMS_FaultUpdatePermission();
    BMS_FaultContext.Status.FaultLevel =BMS_FaultCalculateLevel(BMS_FaultContext.Status.ActiveFaults);

    xSemaphoreGive(BMS_FaultMutex);
}
/**
 * 100ms任务入口
 * @brief  故障模块任务入口函数
 * @param  pvParameters: 任务参数，未使用
 * @note   此任务周期性轮询BQ76920的SYS_STAT寄存器，更新故障状态。
 *         并根据故障状态计算充放电和均衡权限。
 */
void BMS_FaultTaskEntry(void *pvParameters)
{
    TickType_t lastWakeTime;

    (void)pvParameters;

    lastWakeTime = xTaskGetTickCount();

    while(1)
    {
        BMS_FaultPoll();
        vTaskDelayUntil(&lastWakeTime,pdMS_TO_TICKS(BMS_FAULT_POLL_PERIOD_MS));
    }
}

/**
 * @brief  故障模块轮询函数
 * @note   此函数在100ms任务中调用，轮询BQ76920的SYS_STAT寄存器，
 *         更新故障状态，并根据故障状态计算充放电和均衡权限。
 */
static void BMS_FaultPoll(void)
{
    uint8_t sysStat = 0u;
    uint8_t sysCtrl2 = 0u;

    BQ769X0_ResultTypedef statResult;
    BQ769X0_ResultTypedef ctrlResult;

    BMS_FaultBitmapTypedef afeFaults;
    BMS_FaultActionTypedef action;

    //防止在 Mutex 尚未创建或创建失败时，继续调用 xSemaphoreTake
    if(BMS_FaultMutex == NULL)
    {
        return;
    }

    /*
     * Fault任务与上位机MOS命令可能同时访问状态及BQ寄存器。
     * 整轮轮询持有mutex，保证“读状态→算动作→执行保护”不可被打断。
     */
    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);

    //AFE未就绪：首次初始化尚未完成时等待，初始化失败后才尝试安全关闭MOS
    if(BMS_FaultContext.Status.AfeReady == false)
    {
        /*
        * Monitor至少完成一次初始化尝试后，软件I2C才已经初始化，
        * 此时Fault模块才允许通过I2C尝试强制关闭双MOS。
        */
        if((BMS_FaultContext.AfeInitAttempted == true) &&
            ((BMS_FaultContext.Status.ChargeMosState != BMS_MOS_STATE_OFF) ||
             (BMS_FaultContext.Status.DischargeMosState != BMS_MOS_STATE_OFF)))
        {
            BMS_ERROR("AFE未初始化完成，强制关闭双MOS");
            BMS_FaultForceSafeOff();
        }
        xSemaphoreGive(BMS_FaultMutex);
        return;
    }

    //读取SYS_STAT

    statResult = BQ769x0_ReadSysStat(&sysStat);

    if(statResult != BQ_RESULT_OK)
    {
        BMS_FaultHandleCommResult(statResult);
        BMS_FaultUpdatePermission();
        BMS_FaultContext.Status.FaultLevel =BMS_FaultCalculateLevel(BMS_FaultContext.Status.ActiveFaults);
        xSemaphoreGive(BMS_FaultMutex);
        return;
    }

    ctrlResult = BQ769x0_ReadSysCtrl2(&sysCtrl2);

    if(ctrlResult != BQ_RESULT_OK)
    {
        BMS_FaultHandleCommResult(ctrlResult);
        BMS_FaultUpdatePermission();
        BMS_FaultContext.Status.FaultLevel =BMS_FaultCalculateLevel(BMS_FaultContext.Status.ActiveFaults);
        xSemaphoreGive(BMS_FaultMutex);
        return;
    }

    /* 两个关键寄存器都读取成功，才算一次完整通信成功 */
    BMS_FaultHandleCommResult(BQ_RESULT_OK);

    BMS_FaultContext.Status.LastSysStat = sysStat;

    /* 将SYS_STAT转换成统一故障位 */
    afeFaults = BMS_FaultParseSysStat(sysStat);

    /* 只更新AFE故障，保留通信及控制故障 
        旧的AFE故障位被清零；
        通信、控制、初始化等非AFE故障保持不变
    */
    BMS_FaultContext.Status.ActiveFaults &= ~BMS_FAULT_AFE_MASK; 
    //写入本轮检测到的AFE故障
    BMS_FaultContext.Status.ActiveFaults |= afeFaults;
    /*把本轮故障记录到锁存故障图
        LatchedFaults用于保存曾经出现过的故障。
        只要某个故障出现过，对应位就会被置1*/
    BMS_FaultContext.Status.LatchedFaults |= afeFaults;

    /* 用真实SYS_CTRL2同步MOS状态 */
    BMS_FaultUpdateMosState(sysCtrl2);

    /* 计算允许状态 */
    BMS_FaultUpdatePermission();

    /* 根据所有当前故障生成保护动作 */
    action = BMS_FaultBuildAction(BMS_FaultContext.Status.ActiveFaults);

    BMS_FaultApplyProtection(&action);

    /* 检查是否达到恢复条件 */
    BMS_FaultProcessRecovery();

    /* 计算故障等级 */
    //这一行使用的是本轮所有故障检测、保护和恢复处理完成后的最新故障图
    BMS_FaultContext.Status.FaultLevel =BMS_FaultCalculateLevel(BMS_FaultContext.Status.ActiveFaults);

    xSemaphoreGive(BMS_FaultMutex);
}

/**
 * @brief  解析BQ76920的SYS_STAT寄存器，将故障位转换为统一故障位
 * @param  sysStat: BQ76920的SYS_STAT寄存器值
 * @return BMS_FaultBitmapTypedef: 统一故障位
 */
static BMS_FaultBitmapTypedef BMS_FaultParseSysStat(uint8_t sysStat)
{
    BMS_FaultBitmapTypedef faults = BMS_FAULT_NONE;

    if((sysStat & BQ_SYS_STAT_OCD) != 0u)
    {
        faults |= BMS_FAULT_AFE_OCD;
    }

    if((sysStat & BQ_SYS_STAT_SCD) != 0u)
    {
        faults |= BMS_FAULT_AFE_SCD;
    }

    if((sysStat & BQ_SYS_STAT_OV) != 0u)
    {
        faults |= BMS_FAULT_AFE_OV;
    }

    if((sysStat & BQ_SYS_STAT_UV) != 0u)
    {
        faults |= BMS_FAULT_AFE_UV;
    }

    if((sysStat & BQ_SYS_STAT_OVRD_ALERT) != 0u)
    {
        faults |= BMS_FAULT_AFE_OVRD_ALERT;
    }

    if((sysStat & BQ_SYS_STAT_DEVICE_XREADY) != 0u)
    {
        faults |= BMS_FAULT_DEVICE_XREADY;
    }

    return faults;
}

/**
 * @brief 处理BQ76920通信结果并更新通信故障状态
 *
 * 根据通信返回值区分I2C、CRC和读回校验错误，更新连续失败/恢复
 * 计数及累计错误次数。I2C和CRC错误先记录到PendingCommFaults，
 * 连续失败达到门限后再升级到ActiveFaults和LatchedFaults，并禁止
 * 充电、放电和均衡；通信成功时清零连续失败计数并累计恢复次数。
 * @param result BQ76920通信操作返回结果
 * @note 本函数只处理通信相关故障状态和计数。正式故障的清除还需
 *       满足故障恢复条件，不会因为单次通信成功立即清除。
 */
static void BMS_FaultHandleCommResult(BQ769X0_ResultTypedef result)
{
    BMS_FaultStatusTypedef *status = &BMS_FaultContext.Status;

    //将最后一次通讯返回结果结果记录到状态结构体LastCommResult字段
    status->LastCommResult = result;

    if(result == BQ_RESULT_OK)
    {
        status->CommFailCount = 0u;

        /* 
        主要做两件事：
            1.清除尚未形成正式故障的偶发错误；
            2.累计连续通信恢复成功次数
        未形成通信故障的一次偶发错误，到下一次完整成功即结束。 */
        if((status->ActiveFaults & BMS_FAULT_COMM_MASK) == 0u) //表示没有正式的通信故障,但不代表没有发生过偶发错误，也就是错误次数没有达到最低限制
        {
            BMS_FaultContext.PendingCommFaults = BMS_FAULT_NONE;//清除尚未形成正式故障的偶发错误
        }
        //记录通讯成功的次数
        if(status->CommRecoverCount < 0xFFFFu)
        {
            status->CommRecoverCount++;
        }

        return;
    }
    //如果通讯失败，则清除通讯成功次数
    status->CommRecoverCount = 0u;
    //记录通讯失败的次数
    if(status->CommFailCount < 0xFFFFu)
    {
        status->CommFailCount++;
    }
    /* 对通讯错误按照I2C、CRC、Verify分类记录*/
    if(result == BQ_RESULT_I2C_ERROR)
    {
        status->TotalI2cErrors++;
        BMS_FaultContext.PendingCommFaults |= BMS_FAULT_COMM_I2C;
    }
    else if(result == BQ_RESULT_CRC_ERROR)
    {
        status->TotalCrcErrors++;
        BMS_FaultContext.PendingCommFaults |= BMS_FAULT_COMM_CRC;
    }
    else if(result == BQ_RESULT_VERIFY_ERROR)
    {
        status->ActiveFaults |= BMS_FAULT_CONTROL_VERIFY;
        status->LatchedFaults |= BMS_FAULT_CONTROL_VERIFY;
    }

    /* 如果通讯失败次数超过限制，则触发故障*/
    if(status->CommFailCount >= BMS_COMM_FAIL_LIMIT)
    {
        status->ActiveFaults |=
            BMS_FaultContext.PendingCommFaults;
        status->LatchedFaults |=
            BMS_FaultContext.PendingCommFaults;

        status->ChargeAllowed = false;
        status->DischargeAllowed = false;
        status->BalanceAllowed = false;

        BMS_FaultForceSafeOff();
    }
}

/**
 * @brief  根据已经成功读取到的SYS_CTRL2寄存器值，同步充电MOS和放电MOS的真实状态。
 * @param sysCtrl2: BQ76920的SYS_CTRL2寄存器值
 */
static void BMS_FaultUpdateMosState(uint8_t sysCtrl2)
{
    if((sysCtrl2 & BQ_SYS_CTRL2_CHG_ON) != 0u)
    {
        BMS_FaultContext.Status.ChargeMosState = BMS_MOS_STATE_ON;
        BMS_GlobalParam.Charge = BMS_STATE_ENABLE;
    }
    else
    {
        BMS_FaultContext.Status.ChargeMosState = BMS_MOS_STATE_OFF;
        BMS_GlobalParam.Charge = BMS_STATE_DISABLE;

        BMS_FaultContext.Status.ActiveFaults &= ~BMS_FAULT_CHG_UNKNOWN;//清除当前故障位图中的“充电MOS状态未知”故障位，其他故障位保持不变。
    }

    if((sysCtrl2 & BQ_SYS_CTRL2_DSG_ON) != 0u)
    {
        BMS_FaultContext.Status.DischargeMosState = BMS_MOS_STATE_ON;
        BMS_GlobalParam.Discharge = BMS_STATE_ENABLE;
    }
    else
    {
        BMS_FaultContext.Status.DischargeMosState = BMS_MOS_STATE_OFF;
        BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;

        BMS_FaultContext.Status.ActiveFaults &= ~BMS_FAULT_DSG_UNKNOWN;
    }


    /*
     * 双MOS均已从真实寄存器确认关闭后，控制状态已回到安全确定态，
     * 可解除活动UNKNOWN/VERIFY；历史锁存仍保留，等待上层清除。
     */
    if((BMS_FaultContext.Status.ChargeMosState == BMS_MOS_STATE_OFF) &&
       (BMS_FaultContext.Status.DischargeMosState == BMS_MOS_STATE_OFF))
    {
        BMS_FaultContext.Status.ActiveFaults &= ~(BMS_FAULT_UNKNOWN_MASK | BMS_FAULT_CONTROL_VERIFY);
    }
}

/**
 * @brief  把32位故障图转换成比较容易执行的动作结构体。
 * @param faults: 当前故障位图
 * @return 动作结构体
 *          typedef struct
 *          {
 *                bool CloseCharge;
 *                bool CloseDischarge;
 *                bool StopBalance;
 *           } BMS_FaultActionTypedef;
 */
static BMS_FaultActionTypedef BMS_FaultBuildAction(BMS_FaultBitmapTypedef faults)
{
    BMS_FaultActionTypedef action = {false, false, false};

    if((faults & BMS_FAULT_AFE_OV) != 0u)//过压故障，关闭充电MOS和均衡
    {
        action.CloseCharge = true;
        action.StopBalance = true;
    }

    if((faults & BMS_FAULT_AFE_UV) != 0u)//欠压故障，关闭放电MOS和均衡
    {
        action.CloseDischarge = true;
        action.StopBalance = true;
    }

    if((faults & (BMS_FAULT_AFE_OCD | BMS_FAULT_AFE_SCD)) != 0u)//过流和短路故障，关闭充电MOS、放电MOS和均衡
    {
        /*
         * OCD/SCD后显式关闭CHG，
         * 使LOAD_PRESENT检测有效。
         */
        action.CloseCharge = true;
        action.CloseDischarge = true;
        action.StopBalance = true;
    }

    if((faults &
        (BMS_FAULT_DEVICE_XREADY |
         BMS_FAULT_AFE_OVRD_ALERT |
         BMS_FAULT_COMM_MASK |
         BMS_FAULT_UNKNOWN_MASK |
         BMS_FAULT_CONTROL_VERIFY |
         BMS_FAULT_BALANCE_CONTROL |
         BMS_FAULT_INIT)) != 0u)//其他故障，关闭充电MOS、放电MOS和均衡
    {
        action.CloseCharge = true;
        action.CloseDischarge = true;
        action.StopBalance = true;
    }

    return action;
}

/**
 * @brief  通过故障动作结构体来执行硬件层面的保护措施
 * @param action: 故障保护措施结构体
 * @note 调用流程：
 * bms_fault.c
 *   ↓ 调用公开接口
 *BMS_EnergyEmergencyStopBalance()
 *   ↓ 调用内部实现
 *BMS_EnergyStopBalance()
 *   ↓
 * 真正关闭均衡
 */
static void BMS_FaultApplyProtection(const BMS_FaultActionTypedef *action)
{
    if(action == NULL)
    {
        return;
    }

    if(action->StopBalance)
    {
        /**
         * 均衡处于开启状态或者上次均衡关断失败时，尝试关闭均衡。
         */
        if((BMS_EnergyGetBalanceState() != 0u) ||
            ((BMS_FaultContext.Status.ActiveFaults & BMS_FAULT_BALANCE_CONTROL) != 0u))
        {
            BQ769X0_ResultTypedef balanceResult;
            balanceResult = BMS_EnergyEmergencyStopBalance();
            if(balanceResult != BQ_RESULT_OK)
            {
                /**
                 * 均衡关断失败表示CELLBAL实际状态不可信，可能存在持续的
                 * 旁路放电和发热。在确认所有均衡通道关闭前，禁止充放电，
                 * 并强制关闭双MOS。
                */
                BMS_FaultContext.Status.ActiveFaults  |= BMS_FAULT_BALANCE_CONTROL;
                BMS_FaultContext.Status.LatchedFaults |= BMS_FAULT_BALANCE_CONTROL;
                BMS_FaultForceSafeOff();
            }
            else
            {
                //关闭均衡成功
                /*
                * 如果此前因均衡关断失败进入故障，本次真实关断成功后
                * 可以解除活动故障；LatchedFaults仍保留历史记录。
                */
                BMS_FaultContext.Status.ActiveFaults &= ~BMS_FAULT_BALANCE_CONTROL;
            }            
        }


    }

    if(action->CloseCharge)
    {
        if(BMS_FaultCloseMos(BMS_MOS_CHANNEL_CHARGE) != BQ_RESULT_OK)
        {
            //关闭充电MOS失败，强制关闭双MOS
            BMS_FaultForceSafeOff();
        }
    }

    if(action->CloseDischarge)
    {
        if(BMS_FaultCloseMos(BMS_MOS_CHANNEL_DISCHARGE) != BQ_RESULT_OK)
        {
            //关闭放电MOS失败，强制关闭双MOS
            BMS_FaultForceSafeOff();
        }
    }
}

/**
 * @brief  Fault 模块内部执行保护动作时，关闭指定 MOS
 * @param channel: 要关闭的 MOS 通道
 * @return BQ769X0_ResultTypedef
 *          BQ_RESULT_OK: 成功
 *          BQ_RESULT_INVALID_ARG: 无效参数
 *          BQ_RESULT_FAILURE: 失败
 */
/**
 * 流程：
 * 对应MOS已经确认OFF？
    ├─ 是：直接返回OK，不再通信
    └─ 否：先把状态设置成UNKNOWN
              ↓
          调用HAL关闭MOS
              ↓
             成功？
          ┌────┴────┐
          是         否
          ↓          ↓
      状态设为OFF   RecordControlFailure()
      全局状态禁用   状态保持UNKNOWN
      清UNKNOWN故障
 */
static BQ769X0_ResultTypedef BMS_FaultCloseMos(BMS_MosChannelTypedef channel)
{
    BQ769X0_ResultTypedef result;

    if(channel == BMS_MOS_CHANNEL_CHARGE)
    {
        if(BMS_FaultContext.Status.ChargeMosState ==
           BMS_MOS_STATE_OFF)
        {
            return BQ_RESULT_OK;
        }

        BMS_FaultContext.Status.ChargeMosState =
            BMS_MOS_STATE_UNKNOWN;

        result = BMS_Hal_ControlCharge(
            BMS_STATE_DISABLE);

        if(result == BQ_RESULT_OK)
        {
            BMS_FaultContext.Status.ChargeMosState =
                BMS_MOS_STATE_OFF;
            BMS_GlobalParam.Charge = BMS_STATE_DISABLE;

            BMS_FaultContext.Status.ActiveFaults &=
                ~BMS_FAULT_CHG_UNKNOWN;
        }
        else
        {
            BMS_FaultRecordControlFailure(channel, result);
        }

        return result;
    }

    if(channel == BMS_MOS_CHANNEL_DISCHARGE)
    {
        if(BMS_FaultContext.Status.DischargeMosState ==
           BMS_MOS_STATE_OFF)
        {
            return BQ_RESULT_OK;
        }

        BMS_FaultContext.Status.DischargeMosState =
            BMS_MOS_STATE_UNKNOWN;

        result = BMS_Hal_ControlDischarge(
            BMS_STATE_DISABLE);

        if(result == BQ_RESULT_OK)
        {
            BMS_FaultContext.Status.DischargeMosState =
                BMS_MOS_STATE_OFF;
            BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;

            BMS_FaultContext.Status.ActiveFaults &=
                ~BMS_FAULT_DSG_UNKNOWN;
        }
        else
        {
            BMS_FaultRecordControlFailure(channel, result);
        }

        return result;
    }

    return BQ_RESULT_INVALID_ARG;
}

/**
 * @brief  外部模块控制充放电 MOS 的主要入口
 * @note   这是Energy层控制MOS的唯一入口。开启命令必须通过故障许可；
 *         关闭命令始终允许尝试。任何控制失败都按“硬件状态未知”处理，
 *         并立即执行双MOS安全关闭，避免“BQ已执行但软件读回失败”。
 */
/**
 * 流程：BMS_FaultRequestMos()
            ↓
    检查参数和Fault Mutex
            ↓
    获取Fault Mutex
            ↓
    如果请求开启，检查AFE是否就绪
             ↓
    重新计算ChargeAllowed/DischargeAllowed
             ↓
    检查相应MOS是否允许开启
             ↓
    检查另一个MOS是否已经确认关闭
             ↓
    如果开启DSG，先关闭均衡
             ↓
    把目标MOS状态暂时设为UNKNOWN
             ↓
    调用HAL控制MOS并读回确认
            ↓
          成功？
       ┌────┴────┐
       是         否
       ↓          ↓
    更新ON/OFF   记录控制失败
    更新全局状态  强制关闭双MOS
    清UNKNOWN位  更新故障等级
       ↓          ↓
    返回成功     返回硬件错误
 */
BMS_FaultCommandResultTypedef BMS_FaultRequestMos(BMS_MosChannelTypedef channel,BMS_StateTypedef state)
{
    BQ769X0_ResultTypedef result;
    BQ769X0_ResultTypedef balanceResult;
    BMS_MosStateTypedef *mosState;

    if((channel != BMS_MOS_CHANNEL_CHARGE) &&
       (channel != BMS_MOS_CHANNEL_DISCHARGE))
    {
        return BMS_FAULT_CMD_INVALID_ARG;
    }

    if((state != BMS_STATE_ENABLE) &&
       (state != BMS_STATE_DISABLE))
    {
        return BMS_FAULT_CMD_INVALID_ARG;
    }

    if(BMS_FaultMutex == NULL)
    {
        return BMS_FAULT_CMD_NOT_READY;
    }

    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);

    /*
     * AFE未完成初始化时禁止开启。关闭命令仍允许下发，因为安全关闭
     * 不应被任何故障许可阻止。
     */
    if((state == BMS_STATE_ENABLE) &&
       (BMS_FaultContext.Status.AfeReady == false))
    {
        xSemaphoreGive(BMS_FaultMutex);
        return BMS_FAULT_CMD_NOT_READY;
    }

    BMS_FaultUpdatePermission();

    if(state == BMS_STATE_ENABLE)
    {
        if((channel == BMS_MOS_CHANNEL_CHARGE) &&
           (BMS_FaultContext.Status.ChargeAllowed == false))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_DENIED;
        }

        if((channel == BMS_MOS_CHANNEL_DISCHARGE) &&
           (BMS_FaultContext.Status.DischargeAllowed == false))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_DENIED;
        }

        /*
         * 当前业务逻辑不允许CHG和DSG同时开启。必须依据Fault维护的
         * 真实三态判断，而不能只看可能滞后的BMS_GlobalParam。
         */
        if((channel == BMS_MOS_CHANNEL_CHARGE) &&
           (BMS_FaultContext.Status.DischargeMosState !=
            BMS_MOS_STATE_OFF))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_DENIED;
        }

        if((channel == BMS_MOS_CHANNEL_DISCHARGE) &&
           (BMS_FaultContext.Status.ChargeMosState !=
            BMS_MOS_STATE_OFF))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_DENIED;
        }

        /*
         * 放电MOS开启前必须先停止均衡。否则负载电流与均衡电流叠加，
         * 且Energy层的均衡状态可能与硬件CELLBAL1不一致。
         */
        if(channel == BMS_MOS_CHANNEL_DISCHARGE)
        {
            balanceResult = BMS_EnergyEmergencyStopBalance();
            if(balanceResult != BQ_RESULT_OK)
            {
                BMS_FaultContext.Status.ActiveFaults |=
                    BMS_FAULT_BALANCE_CONTROL;
                BMS_FaultContext.Status.LatchedFaults |=
                    BMS_FAULT_BALANCE_CONTROL;
                BMS_FaultForceSafeOff();
                BMS_FaultUpdatePermission();
                BMS_FaultContext.Status.FaultLevel =
                    BMS_FaultCalculateLevel(
                        BMS_FaultContext.Status.ActiveFaults);
                xSemaphoreGive(BMS_FaultMutex);
                return BMS_FAULT_CMD_HW_ERROR;
            }
        }
    }

    if(channel == BMS_MOS_CHANNEL_CHARGE)
    {
        mosState = &BMS_FaultContext.Status.ChargeMosState;

        if(((state == BMS_STATE_ENABLE) &&
            (*mosState == BMS_MOS_STATE_ON)) ||
           ((state == BMS_STATE_DISABLE) &&
            (*mosState == BMS_MOS_STATE_OFF)))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_OK;
        }

        /*
         * 写命令之前先进入UNKNOWN。只有HAL完成写入并再次读回确认，
         * 才能把状态改为ON/OFF。
         */
        *mosState = BMS_MOS_STATE_UNKNOWN;
        result = BMS_Hal_ControlCharge(state);
    }
    else
    {
        mosState = &BMS_FaultContext.Status.DischargeMosState;

        if(((state == BMS_STATE_ENABLE) &&
            (*mosState == BMS_MOS_STATE_ON)) ||
           ((state == BMS_STATE_DISABLE) &&
            (*mosState == BMS_MOS_STATE_OFF)))
        {
            xSemaphoreGive(BMS_FaultMutex);
            return BMS_FAULT_CMD_OK;
        }

        *mosState = BMS_MOS_STATE_UNKNOWN;
        result = BMS_Hal_ControlDischarge(state);
    }

    if(result == BQ_RESULT_OK)
    {
        *mosState = (state == BMS_STATE_ENABLE) ?
            BMS_MOS_STATE_ON : BMS_MOS_STATE_OFF;

        if(channel == BMS_MOS_CHANNEL_CHARGE)
        {
            BMS_GlobalParam.Charge = state;
            BMS_FaultContext.Status.ActiveFaults &=
                ~BMS_FAULT_CHG_UNKNOWN;
        }
        else
        {
            BMS_GlobalParam.Discharge = state;
            BMS_FaultContext.Status.ActiveFaults &=
                ~BMS_FAULT_DSG_UNKNOWN;
        }

        BMS_FaultUpdatePermission();
        BMS_FaultContext.Status.FaultLevel =
            BMS_FaultCalculateLevel(
                BMS_FaultContext.Status.ActiveFaults);
        xSemaphoreGive(BMS_FaultMutex);
        return BMS_FAULT_CMD_OK;
    }

    /*
     * 失败可能发生在“BQ已经写成功、随后读回失败”的位置。
     * 不能恢复旧软件状态，必须保持UNKNOWN并直接强制关闭双MOS。
     */
    BMS_FaultRecordControlFailure(channel, result);
    BMS_FaultForceSafeOff();
    BMS_FaultUpdatePermission();
    BMS_FaultContext.Status.FaultLevel =
        BMS_FaultCalculateLevel(
            BMS_FaultContext.Status.ActiveFaults);
    xSemaphoreGive(BMS_FaultMutex);

    return BMS_FAULT_CMD_HW_ERROR;
}

/**
 * @brief  向 Fault 模块提交故障清除请求
 * @note   本函数只记录请求，不绕过恢复条件。真正清除由100ms Fault任务
 *         在确认电压、负载、通信等条件安全后完成。
 */
void BMS_FaultRequestClear(BMS_FaultBitmapTypedef faultMask)
{
    if(BMS_FaultMutex == NULL)
    {
        return;
    }

    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);
    BMS_FaultContext.ClearRequest |= faultMask;
    xSemaphoreGive(BMS_FaultMutex);
}

//上层预留，现在没有被调用！！！！！！！！！！！！！！！！！！！！！！！！11
/**
 * @brief  把故障模块当前的完整状态复制给调用者。
 */
void BMS_FaultGetStatus(BMS_FaultStatusTypedef *status)
{
    if((status == NULL) || (BMS_FaultMutex == NULL))
    {
        return;
    }

    xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);
    *status = BMS_FaultContext.Status;
    xSemaphoreGive(BMS_FaultMutex);
}

//上层预留，现在没有被调用！！！！！！！！！！！！！！！！！！！！！！！！11
/**
 * @brief  查询故障管理模块当前是否允许开启充电 MOS。
 * @note    默认结果 = false
                ↓
            Fault Mutex存在？
                ├─ 否：返回false
                └─ 是：获取Mutex
                    ↓
                复制ChargeAllowed
                    ↓
          释放Mutex
              ↓
          返回结果

    典型用途是其他模块开启充电之前先判断：
    if(BMS_FaultIsChargeAllowed())
    {
     可以继续请求开启充电MOS 
    }
 */
bool BMS_FaultIsChargeAllowed(void)
{
    bool allowed = false;
    if(BMS_FaultMutex != NULL)
    {
        xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);
        allowed = BMS_FaultContext.Status.ChargeAllowed;
        xSemaphoreGive(BMS_FaultMutex);
    }
    return allowed;
}

//上层预留，现在没有被调用！！！！！！！！！！！！！！！！！！！！！！！！
/**
 * @brief  查询故障管理模块当前是否允许开启放电 MOS。
 * @note    默认结果 = false
                ↓
            Fault Mutex存在？
                ├─ 否：返回false
                └─ 是：获取Mutex
                    ↓
                复制DischargeAllowed
                    ↓
                释放Mutex
                    ↓
                返回结果
 */
bool BMS_FaultIsDischargeAllowed(void)
{
    bool allowed = false;

    if(BMS_FaultMutex != NULL)
    {
        xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);
        allowed = BMS_FaultContext.Status.DischargeAllowed;
        xSemaphoreGive(BMS_FaultMutex);
    }

    return allowed;
}

/**
 * @brief  查询故障管理模块当前是否允许开启均衡 MOS。
 */
/**
 * 流程：
 调用BMS_FaultIsBalanceAllowed()
              ↓
BMS_FaultMutex是否为NULL？
      ┌───────┴───────┐
      是               否
      ↓                ↓
锁未创建            锁句柄有效
返回false               ↓
               xSemaphoreTake()
                      ↓
              锁当前是否被占用？
                ┌─────┴─────┐
                否           是
                ↓            ↓
             立即获得锁    阻塞等待
                └─────┬─────┘
                      ↓
       读取BalanceAllowed到局部变量
                      ↓
               xSemaphoreGive()
                      ↓
                 返回allowed
 */
bool BMS_FaultIsBalanceAllowed(void)
{
    bool allowed = false;

    if(BMS_FaultMutex != NULL)//Fault互斥锁是否已经成功创建。
    {
        xSemaphoreTake(BMS_FaultMutex, portMAX_DELAY);
        allowed = BMS_FaultContext.Status.BalanceAllowed;
        xSemaphoreGive(BMS_FaultMutex);
    }

    return allowed;
}

/**
 * @brief  根据AFE是否就绪和当前活动故障位图，重新计算系统是否允许充电、放电和均衡。
 *
 * 判断原则：
 * OV只禁止充电，允许通过放电降低电压；
 * UV只禁止放电，允许通过充电恢复电压；
 * OCD/SCD及设备、通信、控制类故障同时禁止两个MOS。
 */
static void BMS_FaultUpdatePermission(void)
{
    BMS_FaultBitmapTypedef faults;
    BMS_FaultBitmapTypedef commonBlock;

    faults = BMS_FaultContext.Status.ActiveFaults;
    //这些故障中的任何一个发生，都要同时禁止充电和放电
    commonBlock =
        BMS_FAULT_DEVICE_XREADY |
        BMS_FAULT_AFE_OVRD_ALERT |
        BMS_FAULT_COMM_MASK |
        BMS_FAULT_CONTROL_MASK |
        BMS_FAULT_INIT;

    if(BMS_FaultContext.Status.AfeReady == false)
    {
        BMS_FaultContext.Status.ChargeAllowed = false;
        BMS_FaultContext.Status.DischargeAllowed = false;
        BMS_FaultContext.Status.BalanceAllowed = false;
        return;
    }

    /* 以下故障会禁止充电：
        1：所有共同禁止故障
        2：过压OV
        3：放电过流OCD
        4：短路SCD
        欠压UV不会禁止充电，因为欠压电池需要通过充电恢复。
    */
    BMS_FaultContext.Status.ChargeAllowed =
        ((faults &(commonBlock | BMS_FAULT_AFE_OV | BMS_FAULT_AFE_OCD | BMS_FAULT_AFE_SCD)) == 0u);

    /* 以下故障会禁止放电：
        1：所有共同禁止故障
        2：欠压UV
        3：放电过流OCD
        4：短路SCD
        过压OV不会禁止放电，因为可以通过放电降低电芯电压。
    */
    BMS_FaultContext.Status.DischargeAllowed =
        ((faults &(commonBlock | BMS_FAULT_AFE_UV | BMS_FAULT_AFE_OCD | BMS_FAULT_AFE_SCD)) == 0u);

    /* 只有当前完全没有任何活动故障，才允许均衡 */
    BMS_FaultContext.Status.BalanceAllowed = (faults == BMS_FAULT_NONE);
}

/**
 * @brief  根据当前活动故障位图，计算当前最高故障等级，并保存到FaultLevel
 * @param faults 32位当前故障位图faults，按照“严重 → 保护 → 警告 → 无故障”的优先级，转换成一个总体故障等级。
 */
static BMS_FaultLevelTypedef BMS_FaultCalculateLevel(BMS_FaultBitmapTypedef faults)
{
    BMS_FaultBitmapTypedef criticalFaults;
    BMS_FaultBitmapTypedef protectionFaults;

    /*严重故障清单:
    包含：
        SCD：短路
        DEVICE_XREADY：AFE未准备好
        OVRD_ALERT：AFE异常告警
        COMM_MASK：I?C、CRC等通信故障
        CONTROL_MASK：MOS或均衡控制故障
        INIT：初始化故障
    */
    criticalFaults =
        BMS_FAULT_AFE_SCD |
        BMS_FAULT_DEVICE_XREADY |
        BMS_FAULT_AFE_OVRD_ALERT |
        BMS_FAULT_COMM_MASK |
        BMS_FAULT_CONTROL_MASK |
        BMS_FAULT_INIT;

    /*保护故障清单:
    包含：
        OV：过压
        UV：欠压
        OCD：放电过流
    */
    protectionFaults =
        BMS_FAULT_AFE_OV |
        BMS_FAULT_AFE_UV |
        BMS_FAULT_AFE_OCD;

    /* 优先检查严重故障 */
    if((faults & criticalFaults) != 0u)//不为0，说明faults包含严重故障
    {
        return BMS_FAULT_LEVEL_CRITICAL;
    }
    /* 检查保护故障 */
    if((faults & protectionFaults) != 0u)
    {
        return BMS_FAULT_LEVEL_PROTECTION;
    }
    /* 检查其他故障 */
    if(faults != BMS_FAULT_NONE)
    {
        return BMS_FAULT_LEVEL_WARNING;
    }

    return BMS_FAULT_LEVEL_NONE;
}

/**
 * @brief  当充电或放电 MOS 控制失败时，统一记录故障信息。
 * @note   与周期通信不同，控制失败立即锁定，不等待3次。因为控制命令
 *         可能已被BQ执行，此时继续运行存在不可接受的状态不确定性。
 */
static void BMS_FaultRecordControlFailure(BMS_MosChannelTypedef channel,BQ769X0_ResultTypedef result)
{
    BMS_FaultBitmapTypedef fault;

    fault = (channel == BMS_MOS_CHANNEL_CHARGE) ? BMS_FAULT_CHG_UNKNOWN : BMS_FAULT_DSG_UNKNOWN;

    if(channel == BMS_MOS_CHANNEL_CHARGE)
    {
        BMS_FaultContext.Status.ChargeMosState = BMS_MOS_STATE_UNKNOWN;
    }
    else
    {
        BMS_FaultContext.Status.DischargeMosState = BMS_MOS_STATE_UNKNOWN;
    }

    if(result == BQ_RESULT_I2C_ERROR)
    {
        fault |= BMS_FAULT_COMM_I2C;
        BMS_FaultContext.Status.TotalI2cErrors++;
    }
    else if(result == BQ_RESULT_CRC_ERROR)
    {
        fault |= BMS_FAULT_COMM_CRC;
        BMS_FaultContext.Status.TotalCrcErrors++;
    }
    else
    {
        fault |= BMS_FAULT_CONTROL_VERIFY;
    }

    BMS_FaultContext.Status.LastCommResult = result;
    BMS_FaultContext.Status.CommRecoverCount = 0u;
    BMS_FaultContext.Status.ActiveFaults |= fault;
    BMS_FaultContext.Status.LatchedFaults |= fault;
}

/**
 * @brief  强制关闭双MOS并读回确认
 * @note   底层接口直接写安全值SYS_CTRL2=0x40，不依赖预读成功。
 *         若仍失败，两个MOS都保持UNKNOWN，Fault任务下一周期继续重试。
 */
static void BMS_FaultForceSafeOff(void)
{
    BQ769X0_ResultTypedef result;

    BMS_FaultContext.Status.ChargeMosState =
        BMS_MOS_STATE_UNKNOWN;
    BMS_FaultContext.Status.DischargeMosState =
        BMS_MOS_STATE_UNKNOWN;

    result = BMS_Hal_ForceBothMosOff();
    BMS_FaultContext.Status.LastCommResult = result;

    if(result == BQ_RESULT_OK)
    {
        BMS_FaultContext.Status.ChargeMosState =
            BMS_MOS_STATE_OFF;
        BMS_FaultContext.Status.DischargeMosState =
            BMS_MOS_STATE_OFF;
        BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
        BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;

        BMS_FaultContext.Status.ActiveFaults &=
            ~(BMS_FAULT_UNKNOWN_MASK |
              BMS_FAULT_CONTROL_VERIFY);
    }
    else
    {
        /*
         * 强制关闭本身失败时，必须同时把CHG/DSG都视为未知，
         * 因为无法证明任何一个控制位已经清零。
         */
        BMS_FaultContext.Status.ActiveFaults |=
            BMS_FAULT_UNKNOWN_MASK;
        BMS_FaultContext.Status.LatchedFaults |=
            BMS_FAULT_UNKNOWN_MASK;

        if(result == BQ_RESULT_I2C_ERROR)
        {
            BMS_FaultContext.Status.ActiveFaults |=
                BMS_FAULT_COMM_I2C;
            BMS_FaultContext.Status.LatchedFaults |=
                BMS_FAULT_COMM_I2C;
            BMS_FaultContext.Status.TotalI2cErrors++;
        }
        else if(result == BQ_RESULT_CRC_ERROR)
        {
            BMS_FaultContext.Status.ActiveFaults |=
                BMS_FAULT_COMM_CRC;
            BMS_FaultContext.Status.LatchedFaults |=
                BMS_FAULT_COMM_CRC;
            BMS_FaultContext.Status.TotalCrcErrors++;
        }
        else
        {
            BMS_FaultContext.Status.ActiveFaults |=
                BMS_FAULT_CONTROL_VERIFY;
            BMS_FaultContext.Status.LatchedFaults |=
                BMS_FAULT_CONTROL_VERIFY;
        }
    }
}

/**
 * @brief  处理各类故障的安全恢复和锁存清除
 * @note   恢复只重新开放许可，绝不会自动开启CHG或DSG。
 */
static void BMS_FaultProcessRecovery(void)
{
    BMS_FaultBitmapTypedef active;//保存本次函数调用时的当前活动故障快照
    BMS_FaultBitmapTypedef clearable;

    BQ769X0_ResultTypedef verifyResult;//保存BQ769x0_VerifyProtectionConfig()的返回值

    bool condition;//保存某个故障当前是否满足恢复条件

    active = BMS_FaultContext.Status.ActiveFaults;//复制当前故障位图到active变量

    /* OV：所有有效电芯降至4.10V及以下并连续保持5秒。 */
    //判断是否有OV故障+所有有效电芯电压均降至4.10V及以下
    condition = ((active & BMS_FAULT_AFE_OV) != 0u) && BMS_FaultAllCellsAtOrBelow(BMS_OV_RELEASE_V);
    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.OvReleaseTiming,&BMS_FaultContext.OvReleaseStart))
    {
        BMS_FaultClearSysStatBit(BQ_SYS_STAT_OV);
        BMS_FaultContext.OvReleaseTiming = false;
    }

    /* UV：所有有效电芯升至3.00V及以上并连续保持5秒。 */
    condition = ((active & BMS_FAULT_AFE_UV) != 0u) && BMS_FaultAllCellsAtOrAbove(BMS_UV_RELEASE_V);
    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.UvReleaseTiming,&BMS_FaultContext.UvReleaseStart))
    {
        BMS_FaultClearSysStatBit(BQ_SYS_STAT_UV);
        BMS_FaultContext.UvReleaseTiming = false;
    }

    /*
     * OCD可在负载移除后自动恢复；SCD更严重，必须同时收到人工清除请求。
     */
    condition = ((active & BMS_FAULT_AFE_OCD) != 0u) && BMS_FaultLoadRemoved();
    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.OcdReleaseTiming,&BMS_FaultContext.OcdReleaseStart))
    {
        BMS_FaultClearSysStatBit(BQ_SYS_STAT_OCD);
        BMS_FaultContext.OcdReleaseTiming = false;
    }

    /**
     * SCD:当前存在SCD短路故障
     *              &&
     *     已经收到SCD人工清除请求
     *              &&
     *     已经确认外部负载移除
     */
    condition = ((active & BMS_FAULT_AFE_SCD) != 0u) && 
                ((BMS_FaultContext.ClearRequest & BMS_FAULT_AFE_SCD) != 0u) && 
                BMS_FaultLoadRemoved();
    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.ScdReleaseTiming,&BMS_FaultContext.ScdReleaseStart))
    {
        BMS_FaultClearSysStatBit(BQ_SYS_STAT_SCD);
        BMS_FaultContext.ScdReleaseTiming = false;
    }
    
    /*
     * DEVICE_XREADY稳定5秒后重新校验保护配置。校验成功才清状态位，
     * 避免仅清标志但BQ配置已经丢失。
     */
    //设备未就绪故障的自动恢复；检测到内部芯片故障
    condition =((active & BMS_FAULT_DEVICE_XREADY) != 0u);
    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.DeviceReleaseTiming,&BMS_FaultContext.DeviceReleaseStart))
    {
        //重新校验保护参数
        verifyResult = BQ769x0_VerifyProtectionConfig();
        if(verifyResult == BQ_RESULT_OK)
        { 
            /* 校验成功，清除DEVICE_XREADY故障 */
            BMS_FaultClearSysStatBit(BQ_SYS_STAT_DEVICE_XREADY);
        }
        else
        {
            /* 记录I2C、CRC或者配置读回校验错误 */
            BMS_FaultHandleCommResult(verifyResult);
        }
        BMS_FaultContext.DeviceReleaseTiming = false;
    }

    /* OVRD_ALERT仅在人工确认后尝试清除。 */
    //异常告警的人工确认清除。
    if(((active & BMS_FAULT_AFE_OVRD_ALERT) != 0u) && ((BMS_FaultContext.ClearRequest & BMS_FAULT_AFE_OVRD_ALERT) != 0u))
    {
        BMS_FaultClearSysStatBit(BQ_SYS_STAT_OVRD_ALERT);
    }


    /*
     * 通信恢复：连续5轮关键寄存器读取成功、双MOS确认OFF，
     * 然后再稳定保持5秒。这样不会在总线刚恢复时立刻开放MOS。
     * 条件：
     * 当前有正式通信故障等待恢复（也就是之前有通讯故障）
     *   &&
     * 连续5轮完整通信成功
     *   &&
     * 充电MOS确认关闭
     *   &&
     * 放电MOS确认关闭
     */
    condition =
        ((active & BMS_FAULT_COMM_MASK) != 0u) &&
        (BMS_FaultContext.Status.CommRecoverCount >=
         BMS_COMM_RECOVER_LIMIT) &&
        (BMS_FaultContext.Status.ChargeMosState ==
         BMS_MOS_STATE_OFF) &&
        (BMS_FaultContext.Status.DischargeMosState ==
         BMS_MOS_STATE_OFF);

    if(BMS_FaultReleaseElapsed(condition,&BMS_FaultContext.CommReleaseTiming,&BMS_FaultContext.CommReleaseStart))
    {
        BMS_FaultContext.Status.ActiveFaults &=
            ~BMS_FAULT_COMM_MASK;
        BMS_FaultContext.PendingCommFaults =
            BMS_FAULT_NONE;
        BMS_FaultContext.CommReleaseTiming = false;
    }

    /*
     * 只允许清除“已经不活动”的历史锁存位。仍在活动的故障即使收到
     * 请求也不能被软件抹掉。
     */
    //计算出已经申请+当前已经不活动的故障位
    clearable =
        BMS_FaultContext.ClearRequest & ~BMS_FaultContext.Status.ActiveFaults;
    //清除对应的历史锁存位,注意这里只清除历史记录，不修改：ActiveFaults
    BMS_FaultContext.Status.LatchedFaults &= ~clearable;
    //删除已经处理的清除请求
    BMS_FaultContext.ClearRequest &= ~clearable;

    BMS_FaultUpdatePermission();
}

/**
* @brief  判断所有有效电芯是否都低于指定电压
* @param  limit  电压阈值
* @return true：所有电芯都低于指定电压
*         false：存在电芯电压高于指定电压
*/
static bool BMS_FaultAllCellsAtOrBelow(float limit)
{
    uint8_t index;
    float voltage;

    for(index = 0u; index < BQ_CELL_NUM; index++)
    {
        voltage = BMS_MonitorData.PrimaryCellVoltage[index];

        /* 小于1V视为尚未获得有效采样，不能据此解除OV。 */
        if((voltage < 1.0f) || (voltage > limit))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief  判断所有有效电芯电压是否都大于或等于指定电压
 * @param  limit  电压阈值
 * @return true：所有电芯电压都大于或等于指定电压
 *         false：存在电芯电压低于指定电压
 * 发生UV故障：
 *        ↓
 *   所有电芯电压都 ≥ UV释放电压？
 *   ├─ 否：不能恢复
 *   └─ 是：再连续保持5秒
 *              ↓
 *          尝试清除UV
 */
static bool BMS_FaultAllCellsAtOrAbove(float limit)
{
    uint8_t index;
    float voltage;

    for(index = 0u; index < BQ_CELL_NUM; index++)
    {
        voltage = BMS_MonitorData.PrimaryCellVoltage[index];

        /* 大于5V或低于恢复阈值都不能解除UV。 */
        if((voltage > 5.0f) || (voltage < limit))
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief  判断短路/过流后的外部负载是否已经移除
 * @return true：负载移除
 *         false：负载未移除
 */
static bool BMS_FaultLoadRemoved(void)
{
    BQ769X0_ResultTypedef result;
    bool loadPresent = true;    //默认为有负载，后续根据实际检测结果更新
    float current;

    result = BQ769x0_LoadDetect(&loadPresent);
    if(result != BQ_RESULT_OK)
    {
        BMS_FaultHandleCommResult(result);
        return false;
    }

    current = BMS_MonitorData.OutputCurrent;

    //没有负载+电流足够小，判断为负载移除，返回true
    return (loadPresent == false) && (current >= -0.10f) && (current <= 0.10f);
}

/**
 * @brief  判断恢复条件是否连续保持到规定时间
 * @note   条件中途失效立即清零计时，必须重新连续满足5秒。
 */
static bool BMS_FaultReleaseElapsed(bool condition,bool *timing,TickType_t *start)
{
    TickType_t now;

    //保护参数指针
    if((timing == NULL) || (start == NULL))
    {
        return false;
    }

    //计时条件不满足，立即停止计时
    if(condition == false)
    {
        *timing = false;
        return false;
    }

    now = xTaskGetTickCount();

    //计时条件满足(condition == true)，开始第一次进入计时
    if(*timing == false)
    {
        *timing = true;
        *start = now;//记录第一次计时的时刻
        return false;
    }

    return ((now - *start) >= pdMS_TO_TICKS(BMS_FAULT_RELEASE_DELAY_MS));
}

/**
 * @brief  对SYS_STAT执行写1清除，state寄存器为W1C寄存器
 * @note   成功写清后也不直接删除ActiveFaults，必须等下一轮真实读回
 *         确认该位未再次出现。
 */
static bool BMS_FaultClearSysStatBit(uint8_t mask)
{
    BQ769X0_ResultTypedef result;

    result = BQ769x0_ClearSysStat(mask);
    BMS_FaultContext.Status.LastCommResult = result;

    if(result != BQ_RESULT_OK)
    {
        BMS_FaultHandleCommResult(result);
        return false;
    }

    return true;
}
