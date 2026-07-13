#ifndef BMS_HAL_CONFIG_H
#define BMS_HAL_CONFIG_H

#include "dri_soft_i2c_bq769x0.h"

void BMS_HalCfgSCDDelaySet(BQ769X0_SCDDelayTypedef SCDDelay);
void BMS_HalCfgOCDDelaySet(BQ769X0_OCDDelayTypedef OCDDelay);
void BMS_HalCfgUVDelaySet(BQ769X0_UVDelayTypedef UVDelay);
void BMS_HalCfgOVDelaySet(BQ769X0_OVDelayTypedef OVDelay);
void BMS_HalCfgUVPThresholdSet(uint16_t UVPThreshold);
void BMS_HalCfgOVPThresholdSet(uint16_t OVPThreshold);

#endif /* BMS_HAL_CONFIG_H */
