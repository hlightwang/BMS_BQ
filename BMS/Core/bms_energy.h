#ifndef __BMS_ENERGY_H__
#define __BMS_ENERGY_H__

#include "bms_monitor.h"
#include "bms_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "inf_BQ769_BSP.h"
#include "timers.h"
#include "bms_power.h"

typedef struct
{
	float SocStopChg;			// 停止充电SOC阈值
	float SocStartChg;			// 允许充电SOC阈值
	float SocStopDsg;			// 停止放电SOC阈值
	float SocStartDsg;			// 允许放电SOC阈值

	float BalanceStartVoltage;	// 均衡启动单体电压(V)
	float BalanceDiffeVoltage;	// 均衡压差阈值(V)
	uint32_t BalanceCycleTime;	// 单次均衡时长(s)
	BQ769X0_CellIndexTypedef BalanceRecord;	// 均衡记录，标记开启均衡的单体位掩码

}BMS_EnergyDataTypedef;

typedef enum
{
    BMS_UART_CMD_NONE = 0,
    BMS_UART_CMD_DSG_ON = 1,
    BMS_UART_CMD_DSG_OFF = 2,
    BMS_UART_CMD_CHG_ON = 3,
    BMS_UART_CMD_CHG_OFF = 4,
    BMS_UART_CMD_BALANCE_ON = 5,
    BMS_UART_CMD_BALANCE_OFF = 6,
    BMS_UART_CMD_CLEAR_SCD = 7,
    BMS_UART_CMD_CLEAR_OVRD = 8,
    BMS_UART_CMD_CLEAR_HISTORY = 9,
    BMS_UART_CMD_LIGHT_SLEEP = 10,
    BMS_UART_CMD_WAKE = 11	
}BMS_UartCommandTypedef;

extern volatile BMS_UartCommandTypedef BMS_UartCommand;

extern BMS_EnergyDataTypedef BMS_EnergyData;

uint8_t BMS_EnergyGetBalanceState(void);
BQ769X0_ResultTypedef BMS_EnergyEmergencyStopBalance(void);
void BMS_EnergyManageTaskEntry(void *pvParameters);

#endif
