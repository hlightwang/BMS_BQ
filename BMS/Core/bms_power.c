#include "bms_power.h"
#include "bms_fault.h"
#include "bms_monitor.h"
#include "bms_energy.h"

/*
 * 轻度睡眠模块说明：
 * 1. STM32和FreeRTOS继续运行，不进入STOP或Standby模式；
 * 2. BQ76920保持NORMAL模式，不进入SHIP模式；
 * 3. Fault任务和UART接收继续工作；
 * 4. Monitor、Analysis和Info任务根据本状态降低运行频率；
 * 5. FreeRTOS进入Idle任务后，由vApplicationIdleHook()执行普通Sleep WFI；
 * 6. 进入轻睡前必须确认双MOS关闭，并停止所有电芯均衡。
 */
static volatile BMS_PowerStateTypedef BMS_PowerState = BMS_POWER_RUN;

/* 返回当前电源状态。状态变量只允许本文件内的进入/退出接口修改。 */
BMS_PowerStateTypedef BMS_PowerGetState(void)
{
    return BMS_PowerState;
}

/* 只有状态已经提交为LIGHT_SLEEP时才返回true。 */
bool BMS_PowerIsLightSleep(void)
{
    return BMS_PowerState == BMS_POWER_LIGHT_SLEEP;
}

/**
 * @brief 请求进入轻度睡眠
 * @note 完整步骤：
 *       1. 判断是否已经处于轻睡，避免重复进入；
 *       2. 只允许从RUN状态进入，过渡状态返回BUSY；
 *       3. 先切换到ENTERING_LIGHT_SLEEP，表示开始执行进入流程；
 *       4. 获取Fault模块保存的AFE、通信和MOS状态快照；
 *       5. 确认AFE已就绪，并确认最近一次BQ通信成功；
 *       6. 同时确认BQ真实MOS状态和软件Charge/Discharge状态均为关闭；
 *       7. 强制停止全部均衡，并要求关闭和读回校验成功；
 *       8. 所有条件满足后，将状态提交为LIGHT_SLEEP；
 *       9. 任意检查失败都回退到RUN，并返回对应错误码。
 * @return BMS_PowerResultTypedef 本次进入请求的执行结果
 */
BMS_PowerResultTypedef BMS_PowerEnterLightSleep(void)
{
    BMS_FaultStatusTypedef faultStatus;
    BQ769X0_ResultTypedef balanceResult;

    /* 步骤1：重复进入请求，直接返回ALREADY。 */
    if(BMS_PowerState == BMS_POWER_LIGHT_SLEEP)
    {
        return BMS_POWER_RESULT_ALREADY;
    }

    /* 步骤2：只允许从正常RUN状态开始进入流程。 */
    if(BMS_PowerState != BMS_POWER_RUN)
    {
        return BMS_POWER_RESULT_BUSY;
    }

    /* 步骤3：进入过渡状态，防止其他请求重复执行进入流程。 */
    BMS_PowerState = BMS_POWER_ENTERING_LIGHT_SLEEP;

    /* 步骤4：一次性获取Fault状态快照，保证本次检查使用同一组数据。 */
    BMS_FaultGetStatus(&faultStatus);

    /* 步骤5.1：AFE未初始化完成时，不能确认硬件状态。 */
    if(faultStatus.AfeReady == false)
    {
        BMS_PowerState = BMS_POWER_RUN;
        return BMS_POWER_RESULT_AFE_NOT_READY;
    }

    /* 步骤5.2：最近通信失败时，MOS和保护状态可能不可信。 */
    if(faultStatus.LastCommResult != BQ_RESULT_OK)
    {
        BMS_PowerState = BMS_POWER_RUN;
        return BMS_POWER_RESULT_COMM_ERROR;
    }

    /*
     * 步骤6：同时检查硬件读回状态和软件记录状态。
     * 任意充放电MOS没有确认关闭，都拒绝进入轻睡。
     */
    if((faultStatus.ChargeMosState != BMS_MOS_STATE_OFF) ||
       (faultStatus.DischargeMosState != BMS_MOS_STATE_OFF) ||
       (BMS_GlobalParam.Charge != BMS_STATE_DISABLE) ||
       (BMS_GlobalParam.Discharge != BMS_STATE_DISABLE))
    {
        BMS_PowerState = BMS_POWER_RUN;
        return BMS_POWER_RESULT_MOS_NOT_OFF;
    }

    /* 步骤7：进入轻睡前停止所有均衡，并确认BQ寄存器读回正确。 */
    balanceResult = BMS_EnergyEmergencyStopBalance();
    if(balanceResult != BQ_RESULT_OK)
    {
        BMS_PowerState = BMS_POWER_RUN;
        return BMS_POWER_RESULT_BALANCE_ERROR;
    }

    /* 步骤8：所有安全条件满足，正式提交轻睡状态。 */
    BMS_PowerState = BMS_POWER_LIGHT_SLEEP;
    return BMS_POWER_RESULT_OK;
}

/**
 * @brief 请求退出轻度睡眠
 * @note 完整步骤：
 *       1. 已经处于RUN时返回ALREADY；
 *       2. 只允许从LIGHT_SLEEP退出，其他过渡状态返回BUSY；
 *       3. 先进入WAKING过渡状态；
 *       4. 不恢复MOS、不唤醒BQ、不自动恢复均衡；
 *       5. 将状态提交为RUN，各任务在下一次检查时恢复正常周期。
 * @return BMS_PowerResultTypedef 本次退出请求的执行结果
 */
BMS_PowerResultTypedef BMS_PowerExitLightSleep(void)
{
    /* 步骤1：重复唤醒属于幂等请求，直接返回ALREADY。 */
    if(BMS_PowerState == BMS_POWER_RUN)
    {
        return BMS_POWER_RESULT_ALREADY;
    }

    /* 步骤2：只允许从已经生效的LIGHT_SLEEP状态退出。 */
    if(BMS_PowerState != BMS_POWER_LIGHT_SLEEP)
    {
        return BMS_POWER_RESULT_BUSY;
    }

    /* 步骤3：进入唤醒过渡状态。 */
    BMS_PowerState = BMS_POWER_WAKING;

    /*
     * 步骤4：本阶段没有关闭BQ，也没有进入STM32 STOP，
     * 因此退出时不需要恢复BQ和系统时钟。
     * 为了安全，不自动恢复MOS，也不自动重新开启均衡。
     */

    /* 步骤5：提交RUN状态，各任务随后自动恢复正常周期。 */
    BMS_PowerState = BMS_POWER_RUN;
    return BMS_POWER_RESULT_OK;
}
