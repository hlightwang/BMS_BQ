#include "bms_hal_config.h"

void BMS_HalCfgSCDDelaySet(BQ769X0_SCDDelayTypedef SCDDelay)
{
    BQ769x0_SCDDelaySet(SCDDelay);

}

void BMS_HalCfgOCDDelaySet(BQ769X0_OCDDelayTypedef OCDDelay)
{
    BQ769x0_OCDDelaySet(OCDDelay);
}

void BMS_HalCfgUVDelaySet(BQ769X0_UVDelayTypedef UVDelay)
{
    BQ769x0_UVDelaySet(UVDelay);
}

void BMS_HalCfgOVDelaySet(BQ769X0_OVDelayTypedef OVDelay)
{
    BQ769x0_OVDelaySet(OVDelay);
}

void BMS_HalCfgUVPThresholdSet(uint16_t UVPTHreshold)
{
    BQ769x0_UVPThresholdSet(UVPTHreshold);
}

void BMS_HalCfgOVPThresholdSet(uint16_t OVPTHreshold)
{
    BQ769x0_OVPThresholdSet(OVPTHreshold);
}





