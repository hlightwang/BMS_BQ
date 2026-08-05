#ifndef BMS_HAL_CONTROL_H
#define BMS_HAL_CONTROL_H

#include "dri_soft_i2c_bq769x0.h"




void BMS_Hal_ControlWakeUp(void);
void BMS_Hal_ControlSleep(void);
BQ769X0_ResultTypedef BMS_Hal_ControlDischarge(BMS_StateTypedef state);
BQ769X0_ResultTypedef BMS_Hal_ControlCharge(BMS_StateTypedef state);
BQ769X0_ResultTypedef BMS_Hal_ForceBothMosOff(void);
BQ769X0_ResultTypedef BMS_Hal_ControlCellBalance(BQ769X0_CellIndexTypedef cellIndex,BMS_StateTypedef state);

#endif

