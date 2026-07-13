#ifndef BMS_HAL_MONITOR_H
#define BMS_HAL_MONITOR_H

#include "dri_soft_i2c_bq769x0.h"
#include "Common_debug.h"
#include "bms_monitor.h"
#include "bms_utils.h"


void BMS_HAL_MonitorGetAllCellVoltage(void);
void BMS_HAL_MonitorGetOutputCurrent(void);
void BMS_HAL_MonitorGetTemperature(void);
void BMS_HAL_MonitorGetBatteryVoltage(void);

#endif // BMS_HAL_MONITOR_H
