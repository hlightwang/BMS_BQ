#ifndef __BMS_ENERGY_H__
#define __BMS_ENERGY_H__

#include "bms_monitor.h"
#include "bms_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "inf_BQ769_BSP.h"
#include "timers.h"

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

extern BMS_EnergyDataTypedef BMS_EnergyData;

uint8_t BMS_EnergyGetBalanceState(void);
BQ769X0_ResultTypedef BMS_EnergyEmergencyStopBalance(void);
void BMS_EnergyManageTaskEntry(void *pvParameters);

#endif
