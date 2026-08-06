#include "bms_hal_control.h"

/**
 * @brief BMS唤醒芯片
 *
 */
void BMS_Hal_ControlWakeUp(void)
{
    BQ769x0_WakeUp();
}

/**
 * @brief BMS进入休眠
 *
 */
void BMS_Hal_ControlSleep(void)
{
    BQ769x0_EnterShipMode();
}
/**
 * @brief 放电回路控制
 * @note  BMS_STATE_ENABLE 使能放电
 * @note  BMS_STATE_DISABLE 关闭放电
 */
BQ769X0_ResultTypedef BMS_Hal_ControlDischarge(BMS_StateTypedef state)
{
    return BQ769x0_Control_CHG_DSG(DSG_CONTROL,(BQ769X0_StateTypedef)state);
}

/**
 * @brief 充电回路控制
 * @note  BMS_STATE_ENABLE 使能充电
 * @note  BMS_STATE_DISABLE 关闭充电
 */
BQ769X0_ResultTypedef BMS_Hal_ControlCharge(BMS_StateTypedef state)
{
    return BQ769x0_Control_CHG_DSG(CHG_CONTROL,(BQ769X0_StateTypedef)state);
}

/**
 * @brief Force both charge and discharge MOS off.
 */
BQ769X0_ResultTypedef BMS_Hal_ForceBothMosOff(void)
{
    return BQ769x0_ForceBothMosOff();
}

/**
 * @brief 单体电芯均衡控制
 */
BQ769X0_ResultTypedef BMS_Hal_ControlCellBalance(
    BQ769X0_CellIndexTypedef cellIndex,
    BMS_StateTypedef state)
{
    return BQ769x0_CellBalanceControl(
        (BQ769X0_CellIndexTypedef)cellIndex,
        (BQ769X0_StateTypedef)state);
}
