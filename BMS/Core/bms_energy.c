#include "bms_energy.h"

#define BMS_DBG_TAG "Energy"

extern TimerHandle_t pTimerBalance;

static void BMS_EnergyModeManage(void);
static void BMS_EnergyBalanceManage(void);
static void BMS_EnergyStopBalance(void);
static bool BMS_BlanceStartTimer(uint32_t sec);

volatile uint8_t ReceiveUartFlag = 0;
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
*/
void BMS_BlanceTimerEntry(TimerHandle_t xTimer)
{
    //1.关闭均衡MOS
    BMS_Hal_ControlCellBalance(BQ_CELL_ALL,BMS_STATE_DISABLE);
    //2.清零均衡标志位
    BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
    //3.清零回调Flag
    BalanceTimmeFlag = false;
    //4.清零电压回升时间
    BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();
}

// 均衡管理任务
void BMS_EnergyManageTaskEntry(void *pvParameters)
{
    while (1)
    {
        BMS_EnergyModeManage();
        BMS_EnergyBalanceManage();
        vTaskDelay(1000);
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
    BQ769X0_ResultTypedef result = BQ_RESULT_OK;

    if(ReceiveUartFlag != 0) //收到控制指令
    {
        switch (ReceiveUartFlag)
        {
            case 1: //开启放电
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    
                    //关闭均衡，防止大电流开启放电，冲击放电的同时影响均衡
                    BMS_EnergyStopBalance();

                    result = BMS_Hal_ControlDischarge(BMS_STATE_ENABLE);
                    if(result == BQ_RESULT_OK)
                    {
                        BMS_GlobalParam.Discharge = BMS_STATE_ENABLE;
                        BMS_INFO("开启放电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("开启放电失败，错误码: %d", (int)result);
                    }
                    ReceiveUartFlag = 0;
                    break;
                }
                else if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为充电模式，不能开启放电");
                    BMS_INFO("请先关闭充电");
                    ReceiveUartFlag = 0;
                    break;
                }
                else if (BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前已经在放电模式");
                    ReceiveUartFlag = 0;
                    break;
                }
                break;
            case 2: //关闭放电
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    result = BMS_Hal_ControlDischarge(BMS_STATE_DISABLE);
                    if(result == BQ_RESULT_OK)
                    {
                        BMS_GlobalParam.Discharge = BMS_STATE_DISABLE;
                        BMS_INFO("关闭放电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("关闭放电失败，错误码: %d", (int)result);
                    }
                    ReceiveUartFlag = 0;
                    break;
                }
                else if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为充电模式，不能关闭放电");
                    BMS_INFO("请先关闭充电");
                    ReceiveUartFlag = 0;
                    break;
                }
                else if (BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    BMS_INFO("当前放电模式已关闭");
                    ReceiveUartFlag = 0;
                    break;
                }
                break;
            case 3: //开启充电
                if(BMS_GlobalParam.Charge == BMS_STATE_DISABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    result = BMS_Hal_ControlCharge(BMS_STATE_ENABLE);
                    if(result == BQ_RESULT_OK)
                    {
                        BMS_GlobalParam.Charge = BMS_STATE_ENABLE;
                        BMS_INFO("开启充电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("开启充电失败，错误码: %d", (int)result);
                    }
                    ReceiveUartFlag = 0;
                    break;
                }
                else if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能开启充电");
                    BMS_INFO("请先关闭放电");
                    ReceiveUartFlag = 0;
                    break;
                }
                else if (BMS_GlobalParam.Charge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前已经在充电模式");
                    ReceiveUartFlag = 0;
                    break;
                }
                break;
            case 4: //关闭充电
                if(BMS_GlobalParam.Charge == BMS_STATE_ENABLE && BMS_GlobalParam.Discharge == BMS_STATE_DISABLE)
                {
                    // BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
                    // BMS_Hal_ControlCharge(BMS_STATE_DISABLE);
                    // BMS_INFO("关闭充电模式");
                    // ReceiveUartFlag = 0;
                    // break;
                    result = BMS_Hal_ControlCharge(BMS_STATE_DISABLE);
                    if(result == BQ_RESULT_OK)
                    {
                        BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
                        BMS_INFO("关闭充电模式成功");
                    }
                    else
                    {
                        BMS_ERROR("关闭充电失败，错误码: %d", (int)result);
                    }
                    ReceiveUartFlag = 0;
                    break;
                }
                else if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能关闭充电");
                    BMS_INFO("请先关闭放电");
                    ReceiveUartFlag = 0;
                    break;
                }
                else if (BMS_GlobalParam.Charge == BMS_STATE_DISABLE)
                {
                    BMS_INFO("当前充电模式已关闭");
                    ReceiveUartFlag = 0;
                    break;
                }
                break;
            case 5: //开启均衡
                if(BMS_GlobalParam.Discharge == BMS_STATE_ENABLE)
                {
                    BMS_INFO("当前模式为放电模式，不能开启均衡");
                    BMS_INFO("请先关闭放电");
                    ReceiveUartFlag  = 0;
                    break;
                }

                BMS_GlobalParam.Balance = BMS_STATE_ENABLE;
                ReceiveUartFlag = 0;
                BMS_INFO("开启均衡");
                break;
            case 6: //关闭均衡
                BMS_EnergyStopBalance();

                ReceiveUartFlag = 0;
                BMS_INFO("关闭均衡");
                break;
            default:
                BMS_INFO("未知指令");
                ReceiveUartFlag = 0;
                break;
        }
    }
}

/**
 * @brief  硬件均衡控制停止
*/
static void BMS_EnergyStopBalance(void)
{
    BMS_GlobalParam.Balance = BMS_STATE_DISABLE;

    //停止未结束的均衡定时器并关闭硬件均衡
    if(pTimerBalance != NULL)
    {
        xTimerStop(pTimerBalance, 0);
    }
    //1.关闭均衡MOS
    BMS_Hal_ControlCellBalance(BQ_CELL_ALL,BMS_STATE_DISABLE);
    //2.清零均衡标志位
    BMS_EnergyData.BalanceRecord = BQ_CELL_NONE;
    //3.清零回调Flag
    BalanceTimmeFlag = false;
    //4.清零电压回升时间
    BalanceVoltRiseTime = BALANCE_VOLT_RISE_DELAY + xTaskGetTickCount();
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
                        //控制均衡MOS
                        BMS_Hal_ControlCellBalance((BQ769X0_CellIndexTypedef)BMS_EnergyData.BalanceRecord, BMS_STATE_ENABLE);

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
                            BMS_EnergyStopBalance();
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
