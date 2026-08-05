#ifndef BMS_ANALYSIS_H_
#define BMS_ANALYSIS_H_

#include <stdint.h>
#include "bms_config.h"
#include "bms_monitor.h"
#include "trans_ntc_ocv.h"
#include "Common_debug.h"
#include "bms_fault.h"

typedef struct
{
	// 以下值已经实现了计算
	float SOCMin;				// 最低单体SOC值（剩余电量百分比）
	float SOC0;
	float SOC1;
	float SOC2;
	float SOC3;
	float SOC4;

	float AverageVoltage;		// 电池平均电压�?(V)
	float MaxVoltageDifference;	// 最大电芯间压差(V)
	float PowerReal;			// 电池实时功率(W)
	float CellVoltMax;			// 最大电芯电�?
	float CellVoltMin;			// 最小电芯电�?

	float CapacityRated;		// 电池额定容量(mA/H)
	float CapacityReal;			// 电池实时容量(A/H)  		计算方式用积分一段时间的充放电量
	float CapacityRemain;		// 电池剩余容量(mA/H)
	float CapacityRated_MA;		// 电池额定容量(mA/H)
}BMS_AnalysisDataTypedef;

extern BMS_AnalysisDataTypedef BMS_AnalysisData;

void BMS_AnalysisTaskEntry(void *pvParaeters);

#endif
