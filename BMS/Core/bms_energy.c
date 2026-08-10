#include "bms_energy.h"
#include "bms_fault.h"

#define BMS_DBG_TAG "Energy"

extern TimerHandle_t pTimerBalance;
extern TaskHandle_t  xEnergyManageTaskHandle;

static void BMS_EnergyModeManage(void);
static void BMS_EnergyBalanceManage(void);
static BQ769X0_ResultTypedef BMS_EnergyStopBalance(void);
static bool BMS_BlanceStartTimer(uint32_t sec);
static BQ769X0_ResultTypedef BMS_EnergyFinishBalanceCycle(void);

volatile BMS_UartCommandTypedef  BMS_UartCommand  = BMS_UART_CMD_NONE;
volatile bool BalanceTimmeFlag = false;
static uint32_t BalanceVoltRiseTime = 0;


BMS_EnergyDataTypedef BMS_EnergyData =
{
	.SocStopChg   	= SOC_STOP_CHG_VALUE,
	.SocStartChg  	= SOC_START_CHG_VALUE,
	.SocStopDsg   	= SOC_STOP_DSG_VALUE,
	.SocStartDsg  	= SOC_START_DSG_VALUE,

	.BalanceStartVoltage = TLB_BALANCE_VOLTAGE,
	.BalanceDiffeVoltage = BALANCE_DIFFE_VOLTAGE,
	.BalanceCycleTime 	 = BALANCE_CYCLE_TIME,
	.BalanceRecord 		 = BQ_CELL_NONE,
};

/**
 * @brief 均衡定时器回调函数
 * 均衡时间到期，只通知Energy任务，真正关闭均衡由Energy任务执行
 */
void BMS_BlanceTimerEntry(TimerHandle_t xTimer)
{
    (void)xTimer;
    if(xEnergyManageTaskHandle != NULL)
    {
        xTaskNotifyGive(xEnergyManageTaskHandle);
    }
    // BQ769X0_ResultTypedef result;

    // //1.关闭均衡MOS
    // result = BMS_Hal_ControlCellBalance(BQ_CELL_ALL,BMS_STATE_DISABLE);
    // if(result != BQ_RESULT_OK)
    // {
    //     BMS_ERROR("均衡定时关闭失败，错误码: %d", (int)result);
    //     BMS_FaultReportBalanceFailure(result);
    //     return;
    // }
    // //2.清零均衡标志位
    // BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
    // //3.清零回调Flag
    // BalanceTimmeFlag = false;
    // //4.清零电压回升时间
    // BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();
}

// 均衡管理任务
/**等待逻辑：
 * Energy任务执行到ulTaskNotifyTake()
             ↓
当前是否已经有通知？
      ┌──────┴──────┐
     有              没有
      ↓               ↓
立即返回非0       进入阻塞态等待
                      ↓
             最多等待1秒
                ┌─────┴─────┐
           期间收到通知     1秒都没通知
                ↓              ↓
          立即结束等待      超时结束等待
          返回非0           返回0
 */
void BMS_EnergyManageTaskEntry(void *pvParameters)
{
    BQ769X0_ResultTypedef result;
    (void)pvParameters;
    while (1)
    {
        BMS_EnergyModeManage();
        BMS_EnergyBalanceManage();
        /*
         * 最多等待1秒。
         * 如果均衡定时器到期，会立即被通知唤醒。
         */
        if(ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000u)) > 0)
        {
            BMS_INFO("均衡定时器到期");
            result = BMS_EnergyFinishBalanceCycle();
            if(result != BQ_RESULT_OK)
            {
                BMS_ERROR("均衡定时器到期，关闭均衡失败，错误码: %d", (int)result);
                BMS_FaultReportBalanceFailure(result);
            }
            else
            {
                BMS_INFO("本轮均衡结束");
            }
        }
    }
}

/**
 * @brief 处理充放电模式控制指令
 * @note 必须先完成BQ76920的MOS控制及SYS_CTRL2读回校验，
 *       确认成功后才能更新BMS_GlobalParam，防止I2C通信失败时
 *       软件记录与MOS实际状态不一致。
 */
static void BMS_EnergyModeManage(void)
{
    BMS_FaultCommandResultTypedef result = BMS_FAULT_CMD_OK;
    BQ769X0_ResultTypedef balanceResult;
    BMS_FaultStatusTypedef faultStatus = {0};
    BMS_FaultBitmapTypedef clearableFaults;

    if(BMS_UartCommand != 0) //收到控制指令
    {
        switch (BMS_UartCommand)
        {
            case BMS_UART_CMD_DSG_ON: //开启放电
                if(BMS_PowerIsLightSleep())
                {
                    BMS_INFO("当前模式为轻睡模式，不能开启放电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    
                    result = BMS_FaultRequestMos(BMS_MOS_CHANNEL_DISCHARGE,BMS_STATE_ENABLE);
                    if(result == BMS_FAULT_CMD_OK)
                    {
                        BMS_GlobalParam.Discharge = BMS_STATE_ENABLE;
                        BMS_INFO("开启放电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("开启放电失败，错误码: %d", (int)result);
                    }
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为充电模式，不能开启放电");
                    BMS_INFO("请先关闭充电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if (BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前已经在放电模式");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                break;
            case BMS_UART_CMD_DSG_OFF: //关闭放电
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    result = BMS_FaultRequestMos(
                        BMS_MOS_CHANNEL_DISCHARGE,
                        BMS_STATE_DISABLE);
                    if(result == BMS_FAULT_CMD_OK)
                    {
                        BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;
                        BMS_INFO("关闭放电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("关闭放电失败，错误码: %d", (int)result);
                    }
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为充电模式，不能关闭放电");
                    BMS_INFO("请先关闭充电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if (BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    BMS_INFO("当前放电模式已关闭");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                break;
            case BMS_UART_CMD_CHG_ON: //开启充电
                if(BMS_PowerIsLightSleep())
                {
                    BMS_INFO("当前模式为轻睡模式，不能开启充电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    result = BMS_FaultRequestMos(BMS_MOS_CHANNEL_CHARGE,BMS_STATE_ENABLE);
                    if(result == BMS_FAULT_CMD_OK)
                    {
                        BMS_GlobalParam.Charge = BMS_STATE_ENABLE;
                        BMS_INFO("开启充电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("开启充电失败，错误码: %d", (int)result);
                    }
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能开启充电");
                    BMS_INFO("请先关闭放电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if (BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前已经在充电模式");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                break;
            case BMS_UART_CMD_CHG_OFF: //关闭充电
                if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    // BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
                    // BMS_Hal_ControlCharge(BMS_STATE_DISABLE);
                    // BMS_INFO("关闭充电模式");
                    // ReceiveUartFlag = 0;
                    // break;
                    result = BMS_FaultRequestMos(BMS_MOS_CHANNEL_CHARGE,BMS_STATE_DISABLE);
                    if(result == BMS_FAULT_CMD_OK)
                    {
                        BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
                        BMS_INFO("关闭充电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("关闭充电失败，错误码: %d", (int)result);
                    }
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能关闭充电");
                    BMS_INFO("请先关闭放电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                else if (BMS_GlobalParam.Charge == BMS_STATE_DISABLE)
                {
                    BMS_INFO("当前充电模式已关闭");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                break;
            case BMS_UART_CMD_BALANCE_ON: //开启均衡
                if(BMS_PowerIsLightSleep())
                {
                    BMS_INFO("当前模式为轻睡模式，不能开启均衡");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }
                if(BMS_FaultIsBalanceAllowed() == false)
                {
                    BMS_INFO("当前存在故障，不能开启均衡");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }

                if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能开启均衡");
                    BMS_INFO("请先关闭放电");
                    BMS_UartCommand = BMS_UART_CMD_NONE;
                    break;
                }

                BMS_GlobalParam.Balance = BMS_STATE_ENABLE;
                BMS_UartCommand = BMS_UART_CMD_NONE;
                BMS_INFO("开启均衡");
                break;
            case BMS_UART_CMD_BALANCE_OFF: //关闭均衡
                balanceResult = BMS_EnergyStopBalance();
                if(balanceResult == BQ_RESULT_OK)
                {
                    BMS_INFO("关闭均衡成功");
                }
                else
                {
                    BMS_ERROR("关闭均衡失败，错误码: %d", (int)balanceResult);
                    BMS_FaultReportBalanceFailure(balanceResult);
                }
                BMS_UartCommand = BMS_UART_CMD_NONE;
                break;
            case BMS_UART_CMD_CLEAR_SCD: //人工请求清除SCD
                BMS_FaultRequestClear(BMS_FAULT_AFE_SCD);
                BMS_UartCommand = BMS_UART_CMD_NONE;
                BMS_INFO("已提交SCD清除请求");
                break;
            case BMS_UART_CMD_CLEAR_OVRD: //人工请求清除OVRD_ALERT
                BMS_FaultRequestClear(BMS_FAULT_AFE_OVRD_ALERT);
                BMS_UartCommand = BMS_UART_CMD_NONE;
                BMS_INFO("已提交OVRD_ALERT清除请求");
                break;
            case BMS_UART_CMD_CLEAR_HISTORY: //清除已经不活动的历史锁存故障
                BMS_FaultGetStatus(&faultStatus);
                clearableFaults = faultStatus.LatchedFaults &
                                  ~faultStatus.ActiveFaults;
                if(clearableFaults != BMS_FAULT_NONE)
                {
                    BMS_FaultRequestClear(clearableFaults);
                    BMS_INFO("已提交历史故障清除请求");
                }
                else
                {
                    BMS_INFO("当前没有可清除的历史故障");
                }
                BMS_UartCommand = BMS_UART_CMD_NONE;
                break;
            case BMS_UART_CMD_LIGHT_SLEEP: //进入低功耗模式
            {
                BMS_PowerResultTypedef powerResult;
                powerResult = BMS_PowerEnterLightSleep();
                if((powerResult != BMS_POWER_RESULT_OK) && (powerResult != BMS_POWER_RESULT_ALREADY))
                {
                    BMS_ERROR("进入轻睡失败，错误码: %d", (int)powerResult);
                }
                BMS_UartCommand = BMS_UART_CMD_NONE;
                break;
            }
            case BMS_UART_CMD_WAKE:
            {
                BMS_PowerResultTypedef powerResult;
                powerResult = BMS_PowerExitLightSleep();
                if((powerResult != BMS_POWER_RESULT_OK) && (powerResult != BMS_POWER_RESULT_ALREADY))
                {
                    BMS_ERROR("退出轻睡失败，错误码: %d", (int)powerResult);
                }
                BMS_UartCommand = BMS_UART_CMD_NONE;
                break;
            }

            default:
                BMS_INFO("未知指令");
                BMS_UartCommand = BMS_UART_CMD_NONE;
                break;
        }
    }
}

/**
 * @brief  硬件均衡控制停止
*/
static BQ769X0_ResultTypedef BMS_EnergyStopBalance(void)
{
    BQ769X0_ResultTypedef result;

    //停止未结束的均衡定时器并关闭硬件均衡
    if(pTimerBalance != NULL)
    {
        xTimerStop(pTimerBalance, 0);
    }
    //1.关闭均衡MOS
    result = BMS_Hal_ControlCellBalance(BQ_CELL_ALL,BMS_STATE_DISABLE);
    if(result != BQ_RESULT_OK)
    {
        return result;
    }
    /*
     * 只有关闭并读回确认成功后，才能同步软件状态。
     */
    BMS_GlobalParam.Balance = BMS_STATE_DISABLE;
    //2.清零均衡标志位
    BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
    //3.清零回调Flag
    BalanceTimmeFlag = false;
    //4.清零电压回升时间
    BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();

    return BQ_RESULT_OK;
}

BQ769X0_ResultTypedef BMS_EnergyEmergencyStopBalance(void)
{
    return BMS_EnergyStopBalance();
}

/**
 * @brief  启动均衡定时器
*/
static bool BMS_BlanceStartTimer(uint32_t sec)
{
    if(pTimerBalance == NULL)
    {
        BMS_ERROR("均衡定时器未创建");
        return false;
    }

    return xTimerChangePeriod(pTimerBalance, pdMS_TO_TICKS(sec*1000), 0) == pdPASS;
}

/**
 * @brief 获取均衡状态显示使用的均衡状态
 * @return 0=未均衡,1=等待电压稳定,2=均衡指令校验,3=均衡中
 */
uint8_t BMS_EnergyGetBalanceState(void)
{
    if(BMS_GlobalParam.Balance == BMS_STATE_DISABLE)
    {
        return 0u;
    }

    if(BalanceTimmeFlag == true)
    {
        return 3u;
    }

    if((int32_t)(BalanceVoltRiseTime - xTaskGetTickCount()) > 0)
    {
        return 2u;
    }
    return 1u;
}

static void BMS_EnergyBalanceManage(void)
{
    uint8_t index;
    float Minvoltage;

    //1.当在非均衡状态时使能均衡
    if(BalanceTimmeFlag == false && BMS_GlobalParam.Balance == BMS_STATE_ENABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
    {
        //2.均衡延迟时间已到
        if(BalanceVoltRiseTime <= xTaskGetTickCount())
        {
            //3.当在充电状态时启动均衡
            if((BMS_GlobalParam.SysMode == BMS_MODE_STANDBY) || (BMS_GlobalParam.SysMode == BMS_MODE_CHARGE))
            {
                //获取最小电压值
                Minvoltage = BMS_MonitorData.ProcessCellVoltage[0].CellVoltage;
                //4.1 判断单体电压是否超过均衡起始电压
                if(BMS_MonitorData.ProcessCellVoltage[4].CellVoltage > BMS_EnergyData.BalanceStartVoltage)
                {
                    float CmpVoltage;
                    //5.1 判断是否超过均衡压差并置均衡标志位
                    for(index = 1; index < BQ_CELL_NUM + 1; index++)
                    {
                        //从高到低遍历电压最小
                        CmpVoltage = BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM - index].CellVoltage;
                        //判断是否超过均衡压差
                        if(CmpVoltage - Minvoltage > BMS_EnergyData.BalanceDiffeVoltage)
                        {
                            bool result = false;
                            //记录被均衡的编号
                            uint8_t CellNumber = BMS_MonitorData.ProcessCellVoltage[BQ_CELL_NUM - index].CellNumber;
                            //被均衡的边界判断
                            if(CellNumber == 0)
                            {
                                //第一节的均衡点，判断第二节有没有均衡标志
                                if((BMS_EnergyData.BalanceRecord & 0x02) == 0)
                               {
                                    result = true;
                                }
                            }
                            else if (CellNumber + 1 == BQ_CELL_NUM)
                            {
                                //最后一节的均衡点，判断前一节有没有均衡标志
                                if((BMS_EnergyData.BalanceRecord & (1 << (CellNumber - 1))) == 0)
                                {
                                    result = true;
                                }
                            }
                            else
                            {
                                //中间均衡点，判断前后有没有均衡标志
                                if((BMS_EnergyData.BalanceRecord & (1 << (CellNumber - 1))) == 0 &&
                                (BMS_EnergyData.BalanceRecord & (1 << (CellNumber + 1))) == 0)
                                {
                                    result = true;
                                }
                            }
                            //将满足条件的记录到本次循环的均衡
                            if(result == true)
                            {
                                BMS_EnergyData.BalanceRecord |= (1 << CellNumber);
                            }
                        }
                        else
                        {
                            break;
                        }
                    }
                    //5.2 存在需要均衡的单体则开启均衡功能
                    if(BMS_EnergyData.BalanceRecord != BQ_CELL_NONE)
                    {
                        BQ769X0_ResultTypedef balanceResult;
                        BQ769X0_ResultTypedef stopResult;

                        //控制均衡MOS
                        balanceResult = BMS_Hal_ControlCellBalance((BQ769X0_CellIndexTypedef)BMS_EnergyData.BalanceRecord,BMS_STATE_ENABLE);
                        if(balanceResult != BQ_RESULT_OK)
                        {
                            BMS_ERROR("开启均衡失败，错误码: %d",(int)balanceResult);
                            /*
                            * 开启失败可能是写入成功但读回失败，
                            * 因此必须尝试关闭全部均衡通道。
                            */
                            stopResult = BMS_EnergyStopBalance();
                            /* 将原来开启失败通知Fault模块*/
                            BMS_FaultReportBalanceFailure(balanceResult);
                            /* 如果安全关闭也失败，再记录关闭失败 */
                            if(stopResult != BQ_RESULT_OK)
                            {
                                BMS_FaultReportBalanceFailure(stopResult);
                            }
                            return;
                        }

                        //打印被均衡的单体编号
                        for (uint8_t i = 0; i < 16; i++) {
                            if (BMS_EnergyData.BalanceRecord & (1 << i)) {
                                BMS_INFO("均衡单体第%d节", i + 1);
                                break;
                            }
                        }

                        //启动定时器均衡周期时间等待
                        if (!BMS_BlanceStartTimer(BMS_EnergyData.BalanceCycleTime))
                        {
                            BMS_ERROR("启动均衡定时器失败");
                            /*
                            * 均衡已经开启但定时器启动失败，
                            * 必须立即关闭均衡，避免无限期导通。
                            */
                            stopResult = BMS_EnergyStopBalance();
                            if(stopResult != BQ_RESULT_OK)
                            {
                                BMS_ERROR("关闭均衡失败，错误码: %d",(int)stopResult);
                                BMS_FaultReportBalanceFailure(stopResult);
                            }
                            return;
                        }
                        //BlanceFlag置1表示禁止接通
                        BalanceTimmeFlag = true;
                        BMS_INFO("开始均衡");

                        return;
                    }
                }
                //4.2 没有需要均衡的单体则清标志位
                BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
            }
            //3.2 没均衡工作再等下次查询
            BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();
        }
    }
}

/**
 * @brief 结束当前一次均衡周期
 */
static BQ769X0_ResultTypedef BMS_EnergyFinishBalanceCycle(void)
{
    BQ769X0_ResultTypedef result;

    //1.关闭均衡MOS
    result = BMS_Hal_ControlCellBalance(BQ_CELL_ALL,BMS_STATE_DISABLE);
    if(result != BQ_RESULT_OK)
    {
        return result;
    }
    /*
     * 只有关闭并读回确认成功后，才能同步软件状态。
     */
    //2.清零均衡标志位
    BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
    //3.清零回调Flag
    BalanceTimmeFlag = false;
    //4.清零电压回升时间
    BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();

    return BQ_RESULT_OK;
}
