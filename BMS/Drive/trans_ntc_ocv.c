#include "trans_ntc_ocv.h"

// 10K NTC 5%热敏电阻温度转换表 (单位: ℃)
// 温度范围: -20℃ ~ 100℃
// 数组下标0对应-20℃，下标30对应100℃

// 当前搜索起始下标 (记录上一次位置，加快检索速度)
static uint8_t TemNA = 6;  // 默认从0℃附近开始(下标6)

//---------20,-16,-12,-8,-4,0,4,8 ... 100------------//
// 10K NTC 5%热敏电阻阻值对应表
static const uint16_t TemD[31] =
{
    2890, 2817, 2735, 2642, 2541, 2431, 2318, 2202, 2127, 2007,
    1846, 1687, 1546, 1422, 1309, 1202, 1099, 1001, 907, 817,
    727, 677, 613, 550, 496, 452, 414, 379, 345, 311, 277
};

/**
 * @brief NTC采样ADC原始值转换为实际温度值
 * @param uiADCV 采集的ADC换算阻值
 * @return int16_t 温度(放大10倍，例如250代表25.0℃，负数代表零下)
 */
int16_t Com_BQ769_TempChange(uint16_t uiADCV)
{
    uint8_t ucA = 32, TemNK = 0;
    int16_t uiD = 0;

    TemNK = TemNA;
    // ADC值偏小(阻值偏小，温度偏高)，向后检索
    if (uiADCV < TemD[TemNK])
    {
        while (--ucA)
        {
            if (TemNK < 30)
            {
                TemNK++;
                if (uiADCV >= TemD[TemNK])
                {
                    uiD = -200 + TemNK * (int)40;
                    uiD = uiD - ((int)40) * (uiADCV - TemD[TemNK]) / (TemD[TemNK - 1] - TemD[TemNK]);
                    break;
                }
            }
            else
            {
                uiD = 1000; // 上限100.0℃
                break;
            }
        }
    }
    // ADC值偏大(阻值偏大，温度偏低)，向前检索
    else if (uiADCV >= TemD[TemNK - 1])
    {
        while (--ucA)
        {
            if (TemNK > 1)
            {
                TemNK--;
                if (uiADCV < TemD[TemNK - 1])
                {
                    uiD = -200 + TemNK * (int)40;
                    uiD = uiD - ((int)40) * (uiADCV - TemD[TemNK]) / (TemD[TemNK - 1] - TemD[TemNK]);
                    break;
                }
            }
            else
            {
                uiD = -200; // 下限-20.0℃
                break;
            }
        }
    }
    // 落在当前区间，直接线性插值
    else
    {
        uiD = -200 + TemNK * (int)40;
        uiD = uiD - ((int)40) * (uiADCV - TemD[TemNK]) / (TemD[TemNK - 1] - TemD[TemNK]);
    }
    // 保存本次下标，下次快速查找
    TemNA = TemNK;

    // 负数补码换算 + 系数修正(乘以0.9)
    if (uiD & 0x8000)
    {
        uiD &= ~0x8000;
        uiD = 0x8000 - uiD;
        uiD = uiD * 90 / 100;
        uiD &= 0x7fff;
        uiD |= 0x8000;
    }
    else
    {
        uiD = uiD * 90 / 100;
    }
    return uiD;
}

// 单体电芯开路电压OCV-SOC对照表 单位mV，下标0~100对应0%~100%SOC
uint16_t SocOcvTab[101] =
{
    3282,                                                       // 0%
    3309, 3334, 3357, 3378, 3398, 3417, 3434, 3449, 3464, 3477, // 1%~10%
    3489, 3500, 3510, 3520, 3528, 3536, 3543, 3549, 3555, 3561, // 11%~20%
    3566, 3571, 3575, 3579, 3583, 3586, 3590, 3593, 3596, 3599, // 21%~30%
    3602, 3605, 3608, 3611, 3615, 3618, 3621, 3624, 3628, 3632, // 31%~40%
    3636, 3640, 3644, 3648, 3653, 3658, 3663, 3668, 3674, 3679, // 41%~50%
    3685, 3691, 3698, 3704, 3711, 3718, 3725, 3733, 3741, 3748, // 51%~60%
    3756, 3765, 3773, 3782, 3791, 3800, 3809, 3818, 3827, 3837, // 61%~70%
    3847, 3857, 3867, 3877, 3887, 3897, 3908, 3919, 3929, 3940, // 71%~80%
    3951, 3962, 3973, 3985, 3996, 4008, 4019, 4031, 4043, 4055, // 81%~90%
    4067, 4080, 4092, 4105, 4118, 4131, 4145, 4158, 4172, 4185  // 91%~100%
};

/**
 * @brief 单体开路电压mV转换为SOC百分比
 *
 * @param fVol 电芯电压,单位mV
 * @return float SOC数值(0.0 ~ 100.0)
 */
float Com_BQ769_VolToSoc(uint16_t fVol)
{
    // 边界判断
    if (fVol < SocOcvTab[0])
    {
        return 0.0f;
    }
    else if (fVol > SocOcvTab[100])
    {
        return 100.0f;
    }

    // 边界已经提前处理，所以这里可以直接从1开始搜索，避免出现index-1越界的情况
    uint8_t index = 1u;
    while ((fVol > SocOcvTab[index]) && (index < 100u))
    {
        index++;
    }
    // 区间内线性插值计算SOC
    return (float)(index - 1u) + ((float)fVol - (float)SocOcvTab[index - 1u]) / ((float)SocOcvTab[index] - (float)SocOcvTab[index - 1u]);
}
