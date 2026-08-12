#ifndef __APPLICATION_H
#define __APPLICATION_H

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "Common_debug.h"
#include "dri_soft_i2c_bq769x0.h"
#include "bms_hal_monitor.h"
#include "bms_monitor.h"
#include "bms_analysis.h"
#include "bms_fault.h"



void App_freeRtos_Start(void);

#endif 
