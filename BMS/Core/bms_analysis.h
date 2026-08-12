#ifndef BMS_ANALYSIS_H_
#define BMS_ANALYSIS_H_

#include <stdint.h>
#include "bms_config.h"
#include "bms_monitor.h"
#include "trans_ntc_ocv.h"
#include "Common_debug.h"
#include "bms_fault.h"


typedef enum
{
    BMS_SOC_MODE_OCV = 0,  /* 开路电压法 */
    BMS_SOC_MODE_AH = 1,   /* 安时积分法 */
    BMS_SOC_MODE_POLARIZTION = 2, /* 极化电压法 */
} BMS_SocModeTypedef ;

typedef struct
{
	// 以下数值通过程序运算得到
	float SOCOcv;				// 开路电压法的SOC值，其实就是SOCMin，用最小电芯电压计算
	float SOCAh;				// 安时积分SOC
	float SOCTemp;				// 温度修正SOC值
	float SOC;					// 最终SOC值


	float SOCMin;				// 最低单体SOC值（剩余电量百分比）
	float SOC0;				    // 0号电芯SOC
	float SOC1;				    // 1号电芯SOC
	float SOC2;				    // 2号电芯SOC
	float SOC3;				    // 3号电芯SOC
	float SOC4;				    // 4号电芯SOC

	float AverageVoltage;		// 电芯平均电压(V)
	float MaxVoltageDifference;	// 电芯之间最大压差(V)
	float PowerReal;			// 电池实时功率(W)
	float CellVoltMax;			// 单体电芯最高电压(V)
	float CellVoltMin;			// 单体电芯最低电压(V)


	float CapacityReal;			// 电池实时容量(mAh)  	
	
	float CapacityRemainMAh;		// 电池剩余容量(mAh)	// 通过一段时间充放电电流积分计算
	float CapacityRatedInit;	// 电池额定容量(mAh)  	// 初始化容量	
	float CapacityRatedChange;	// 电池实时容量，随着温度变化而变化，单位mAh

	BMS_SocModeTypedef SocMode;	// 当前SOC计算模式
}BMS_AnalysisDataTypedef;

extern BMS_AnalysisDataTypedef BMS_AnalysisData;

void BMS_AnalysisTaskEntry(void *pvParameters);

#endif
