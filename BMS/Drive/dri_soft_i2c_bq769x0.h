#ifndef __DRI_SOFT_I2C_BQ769X0_H__
#define __DRI_SOFT_I2C_BQ769X0_H__

#include "bms_config.h"
#include "stm32f1xx_hal.h"
#include "Inf_BQ769_BSP.h"
#include "Common_debug.h"
#include "dri_soft_i2c.h"
#include "trans_ntc_ocv.h"
#include "stdbool.h"
#include "stdlib.h"

/* BQ769X0 Protection delay enums */
typedef enum
{
    BQ_SCD_DELAY_50us  = 0x00,
    BQ_SCD_DELAY_100us = 0x01,
    BQ_SCD_DELAY_200us = 0x02,
    BQ_SCD_DELAY_400us = 0x03,
}BQ769X0_SCDDelayTypedef;

typedef enum
{
    BQ_OCD_DELAY_10ms   = 0x00,
    BQ_OCD_DELAY_20ms   = 0x01,
    BQ_OCD_DELAY_40ms   = 0x02,
    BQ_OCD_DELAY_80ms   = 0x03,
    BQ_OCD_DELAY_160ms  = 0x04,
    BQ_OCD_DELAY_320ms  = 0x05,
    BQ_OCD_DELAY_640ms  = 0x06,
    BQ_OCD_DELAY_1280ms = 0x07,
}BQ769X0_OCDDelayTypedef;

typedef enum
{
    BQ_OV_DELAY_1s = 0x00,
    BQ_OV_DELAY_2s = 0x01,
    BQ_OV_DELAY_4s = 0x02,
    BQ_OV_DELAY_8s = 0x03,
}BQ769X0_OVDelayTypedef;

typedef enum
{
    BQ_UV_DELAY_1s  = 0x00,
    BQ_UV_DELAY_4s  = 0x01,
    BQ_UV_DELAY_8s  = 0x02,
    BQ_UV_DELAY_16s = 0x03,
}BQ769X0_UVDelayTypedef;

typedef enum
{
    CHG_CONTROL = 0x01,
    DSG_CONTROL = 0x02,
}BQ769X0_ControlTypedef;

typedef enum
{
    BQ_STATE_ENABLE,
    BQ_STATE_DISABLE,
}BQ769X0_StateTypedef;

typedef enum
{
    BQ_CELL_NONE    = 0x0000,
    BQ_CELL_INDEX1  = 0x0001,
    BQ_CELL_INDEX2  = 0x0002,
    BQ_CELL_INDEX3  = 0x0004,
    BQ_CELL_INDEX4  = 0x0008,
    BQ_CELL_INDEX5  = 0x0010,
    BQ_CELL_INDEX6  = 0x0020,
    BQ_CELL_INDEX7  = 0x0040,
    BQ_CELL_INDEX8  = 0x0080,
    BQ_CELL_INDEX9  = 0x0100,
    BQ_CELL_INDEX10 = 0x0200,
    BQ_CELL_INDEX11 = 0x0400,
    BQ_CELL_INDEX12 = 0x0800,
    BQ_CELL_INDEX13 = 0x1000,
    BQ_CELL_INDEX14 = 0x2000,
    BQ_CELL_INDEX15 = 0x4000,
    BQ_CELL_ALL     = 0x7FFF,
}BQ769X0_CellIndexTypedef;

// BQ769x0采样数据结构体
typedef struct
{
	float CellVoltage[BQ_CELL_NUM];	    // 各单体电芯电压
	float TsxTemperature[BQ_TEM_NUM];	// NTC采集温度
	float OutputCurrent;	            // 充放电回路电流
	float BatteryVoltage;	            // 整包总电压
	float DieTemperature;	            // 芯片内部裸片温度，暂未使用
}BQ769X0_SampleDataTypedef;

extern BQ769X0_SampleDataTypedef BQ769_SampleData;

// 寄存器读写基础接口
uint8_t BQ769x0_WriteReg(uint8_t regAddr, uint8_t data);
uint8_t BQ769x0_WriteRegWithCRC(uint8_t regAddr, uint8_t data);
uint8_t BQ769x0_ReadReg(uint8_t regAddr, uint8_t *data);
uint8_t BQ769x0_ReadRegWithCRC(uint8_t regAddr, uint8_t *data);
uint8_t BQ769x0_ReadRegsWithCRC(uint8_t regAddr, uint8_t *buf, uint8_t len);
uint8_t BQ769x0_ReadRegWithVerify(uint8_t regAddr, uint8_t *data);

void BQ769x0_WakeUp(void);                 // 芯片唤醒
void BQ769x0_GetOffset(void);              // 电流偏移校准
void BQ769x0_Init(void);                   // BQ769x0芯片初始化

float BQ769x0_GetCellVoltage(uint8_t cell_num);    // 获取指定编号单体电压
float BQ769x0_GetBatteryVoltage(void);              // 获取电池总电压
float BQ769x0_GetOutputCurrent(void);               // 获取回路电流
float BQ769x0_GetTemperature(void);                 // 获取NTC温度
void BQ769x0_GetAllCellVoltage(void);               // 读取全部电芯电压

void BQ769x0_Control_CHG_DSG(BQ769X0_ControlTypedef ControlType,BQ769X0_StateTypedef NewState); // 充放电开关控制
bool BQ769x0_LoadDetect(void);                       // 负载检测
void BQ769x0_EnterShipMode(void);                    // 进入休眠运输模式
void BQ769x0_CellBalanceControl(BQ769X0_CellIndexTypedef CellIndex,BQ769X0_StateTypedef NewState); // 单体均衡控制
void BQ769X0_SCDDelaySet(BQ769X0_SCDDelayTypedef SCDDelay); // 短路保护延时配置
void BQ769X0_OCDDelaySet(BQ769X0_OCDDelayTypedef OCDDelay); // 过流保护延时配置
void BQ769X0_UVDelaySet(BQ769X0_UVDelayTypedef UVDelay);    // 欠压保护延时配置
void BQ769X0_OVDelaySet(BQ769X0_OVDelayTypedef OVDelay);    // 过压保护延时配置
void BQ769X0_UVPThresholdSet(uint16_t UVPThreshold_mv);
void BQ769X0_OVPThresholdSet(uint16_t OVPThreshold_mv);

#endif
