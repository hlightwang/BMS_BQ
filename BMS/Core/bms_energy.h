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
	float SocStopChg;			// 停止充电SOC值
	float SocStartChg;			// 开始充电SOC值
	float SocStopDsg;			// 停止放电SOC值
	float SocStartDsg;			// 开始放电SOC值

	float BalanceStartVoltage;	// 均衡开始电压(V)
	float BalanceDiffeVoltage;	// 均衡压差(V)
	uint32_t BalanceCycleTime;	// 均衡周期时间(s)
	BQ769X0_CellIndexTypedef BalanceRecord;	// 均衡记录，被均衡的电芯会被位置位

}BMS_EnergyDataTypedef;

extern BMS_EnergyDataTypedef BMS_EnergyData;

uint8_t BMS_EnergyGetBalanceState(void);
void BMS_EnergyManageTaskEntry(void *pvParameters);

#endif
