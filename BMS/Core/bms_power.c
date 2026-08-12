#include "bms_power.h"
#include "bms_fault.h"
#include "bms_monitor.h"
#include "bms_energy.h"
#include "stm32f1xx_hal.h"   /* 需要用到 SysTick->VAL/LOAD、SCB->SCR、uwTick 这些符号 */

/*
 * 轻度睡眠模块说明：
 * 1. STM32和FreeRTOS继续运行，不进入STOP或Standby模式；
 * 2. BQ76920保持NORMAL模式，不进入SHIP模式；
 * 3. Fault任务和UART接收继续工作；
 * 4. Monitor、Analysis和Info任务根据本状态降低运行频率；
 * 5. FreeRTOS进入Idle任务后，由Tickless(port.c的vPortSuppressTicksAndSleep)统一执行普通Sleep WFI；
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

/* ========== FreeRTOS Tickless 睡眠回调实现 ==========
 * 这两个函数不是普通任务函数，而是FreeRTOS内核在Idle任务里、
 * 进入/退出低功耗睡眠时自动调用的"钩子"。
 * 注意：它们运行在中断被屏蔽、调度器暂停的上下文里，
 *       绝对不能调用任何FreeRTOS API，也不能阻塞等待。 */

/**
 * @brief 进入Tickless睡眠前的准备（每次入睡前执行一次）
 * @param xExpectedIdleTime 内核预计空闲的tick数（本次没用，仅占位）
 * @note  做两件事：
 *        1. 清SLEEPDEEP——保证WFI只进普通Sleep，绝不进STOP/Standby；
 *        2. 记录SysTick当前倒计数值，作为计算"实际睡了多久"的起点。
 */
void BMS_PowerPreSleepProcessing(uint32_t xExpectedIdleTime)
{
    (void)xExpectedIdleTime;   /* 参数暂时不用，加(void)防止编译告警 */

    /* SLEEPDEEP=0 时WFI进入普通Sleep（CPU停、HCLK和外设继续跑）；
     * 如果它是1，WFI会直接进STOP模式，SysTick停走、系统睡死。 */
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;

    __DSB();   /* 内存屏障：保证上面的寄存器修改在WFI执行前真正生效 */
}

/**
 * @brief 退出Tickless睡眠后的时间补偿（每次睡醒后执行一次）
 * @param xExpectedIdleTime 内核预期空闲tick数（本次没用，仅占位）
 * @note  普通Sleep下HCLK不停，SysTick以72MHz继续倒计数，
 *        所以"入睡时的值 - 现在的值"就是真实睡眠时长。
 *        这段时间SysTick中断没发生，HAL_IncTick()没执行，
 *        HAL的uwTick就落后于真实时间，必须在这里补回来。
 */
void BMS_PowerPostSleepProcessing(uint32_t xExpectedIdleTime)
{
    //计算一个FreeRTOS Tick需要经过多少个SysTick硬件计数。
    //每个Tick包含的硬件计数数量
    const uint32_t countsPerTick = (uint32_t)(configCPU_CLOCK_HZ / configTICK_RATE_HZ);
    //本次Tickless睡眠期间，已经完整经过了多少个1 ms Tick。
    uint32_t completeTicks;
    //判断是不是SysTick到期唤醒
    if((SCB->ICSR & SCB_ICSR_PENDSTSET_Msk) != 0u)
    {
        /*
         * SysTick到期唤醒。
         * POST返回后pending的SysTick_Handler还会调用一次HAL_IncTick()。
         */     
        //当前是否有一个等待处理的SysTick中断。
        completeTicks  = xExpectedIdleTime - 1u;  
    }
    else
    {
        /* 外部中断提前唤醒，与port.c第620～624行保持相同算法。 */
        //Tickless长周期计数器还剩多少计数
        uint32_t decrementsLeft = SysTick->VAL;
        //systick计划运行的全部计数 - 当前剩余计数 = 已经经过的计数
        uint32_t completedCounts = xExpectedIdleTime * countsPerTick - decrementsLeft;
        //换算成完整Tick
        completeTicks = completedCounts / countsPerTick;
        if(completeTicks >= xExpectedIdleTime)
        {
            completeTicks = xExpectedIdleTime - 1U;
        }
    }
    /*补偿睡眠期间没有执行的：
    HAL_IncTick();
    确保以下HAL功能的时间仍然正确：
    HAL_GetTick()
    HAL超时判断
    HAL延时
    通信超时
    基于HAL时间的业务代码
    */
    uwTick += completeTicks * (uint32_t)uwTickFreq;
}

uint32_t BMS_PowerFilterExpectedIdleTime(uint32_t expectedIdleTime)
{
    return BMS_PowerIsLightSleep() ? expectedIdleTime : 0u;
}
