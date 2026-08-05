
#include "dri_soft_i2c_bq769x0.h"

static uint16_t BQ769_Gain;
static float    BQ769_Gain_mV;
static int8_t   BQ769_Offset;

static RegisterGroup Registers = {0};
BQ769X0_SampleDataTypedef BQ769_SampleData = {0};

/*
 * @brief: 将底层返回结果转换为BQ769X0结果类型
 */
static BQ769X0_ResultTypedef BQ769x0_ConvertResult(uint8_t result)
{
    switch(result)
    {
        case 0u:
            return BQ_RESULT_OK;

        case 1u:
            return BQ_RESULT_I2C_ERROR;

        case 2u:
            return BQ_RESULT_CRC_ERROR;

        default:
            return BQ_RESULT_VERIFY_ERROR;
    }
}

/*****************************************************************************
 * Basic register read / write (CRC enabled)
 *****************************************************************************/

#define BQ_CRC_MAX_REG_BYTES  32u

static uint8_t BQ769x0_CRC8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0u;
    uint8_t bit;

    while(len-- > 0u)
    {
        crc ^= *data++;
        for(bit = 0u; bit < 8u; bit++)
        {
            if((crc & 0x80u) != 0u)
            {
                crc = (uint8_t)((crc << 1u) ^ 0x07u);
            }
            else
            {
                crc <<= 1u;
            }
        }
    }

    return crc;
}

static uint8_t BQ769x0_WriteRegsWithCRC(uint8_t regAddr, const uint8_t *data, uint8_t len)
{
    uint8_t txData[BQ_CRC_MAX_REG_BYTES * 2u];
    uint8_t firstCrcData[3];
    uint8_t i;

    if((data == NULL) || (len == 0u) || (len > BQ_CRC_MAX_REG_BYTES))
    {
        return 1u;
    }

    firstCrcData[0] = BQ769x0_ADDR_WRITE;
    firstCrcData[1] = regAddr;
    firstCrcData[2] = data[0];

    txData[0] = data[0];
    txData[1] = BQ769x0_CRC8(firstCrcData, 3u);

    for(i = 1u; i < len; i++)
    {
        txData[i * 2u]      = data[i];
        txData[i * 2u + 1u] = BQ769x0_CRC8(&data[i], 1u);
    }

    return I2C_WriteBytes(BQ769x0_ADDR_WRITE, regAddr, txData, (uint16_t)len * 2u);
}

uint8_t BQ769x0_WriteReg(uint8_t regAddr, uint8_t data)
{
    return BQ769x0_WriteRegsWithCRC(regAddr, &data, 1u);
}

uint8_t BQ769x0_WriteRegWithCRC(uint8_t regAddr, uint8_t data)
{
    return BQ769x0_WriteReg(regAddr, data);
}

uint8_t BQ769x0_ReadRegsWithCRC(uint8_t regAddr, uint8_t *buf, uint8_t len)
{
    uint8_t rxData[BQ_CRC_MAX_REG_BYTES * 2u];
    uint8_t firstCrcData[2];
    uint8_t expectedCrc;
    uint8_t i;

    if((buf == NULL) || (len == 0u) || (len > BQ_CRC_MAX_REG_BYTES))
    {
        return 1u;
    }

    if(I2C_ReadBytes(BQ769x0_ADDR_READ, regAddr, rxData, (uint16_t)len * 2u) != 0u)
    {
        return 1u;
    }

    firstCrcData[0] = BQ769x0_ADDR_READ;
    firstCrcData[1] = rxData[0];
    expectedCrc = BQ769x0_CRC8(firstCrcData, 2u);
    if(expectedCrc != rxData[1])
    {
        return 2u;
    }

    for(i = 1u; i < len; i++)
    {
        expectedCrc = BQ769x0_CRC8(&rxData[i * 2u], 1u);
        if(expectedCrc != rxData[i * 2u + 1u])
        {
            return 2u;
        }
    }

    for(i = 0u; i < len; i++)
    {
        buf[i] = rxData[i * 2u];
    }

    return 0u;
}

uint8_t BQ769x0_ReadReg(uint8_t regAddr, uint8_t *data)
{
    return BQ769x0_ReadRegsWithCRC(regAddr, data, 1u);
}

uint8_t BQ769x0_ReadRegWithCRC(uint8_t regAddr, uint8_t *data)
{
    return BQ769x0_ReadReg(regAddr, data);
}

uint8_t BQ769x0_ReadRegWithVerify(uint8_t regAddr, uint8_t *data)
{
    uint8_t val1, val2;
    uint8_t retry = 3;

    while(retry--)
    {
        if(BQ769x0_ReadReg(regAddr, &val1) != 0) { HAL_Delay(1); continue; }
        if(BQ769x0_ReadReg(regAddr, &val2) != 0) { HAL_Delay(1); continue; }
        if(val1 == val2) { *data = val1; return 0; }
        HAL_Delay(1);
    }
    return 1;
}

/*****************************************************************************
 * Chip management
 *****************************************************************************/

void BQ769x0_WakeUp(void)
{
    HAL_GPIO_WritePin(BQ_WakeUp_GPIO_Port, BQ_WakeUp_Pin, GPIO_PIN_SET);
    HAL_Delay(100);
    HAL_GPIO_WritePin(BQ_WakeUp_GPIO_Port, BQ_WakeUp_Pin, GPIO_PIN_RESET);
    HAL_Delay(1000);
}

void BQ769x0_GetOffset(void)
{
    uint8_t gain1 = 0, gain2 = 0;
    BQ769x0_ReadReg(BQ_ADCGAIN1, &gain1);
    BQ769x0_ReadReg(BQ_ADCGAIN2, &gain2);
    printf("gain1=%d, gain2=%d\r\n", gain1, gain2);

    BQ769_Gain    = 365 + (((gain1 & 0x0C) << 1) | ((gain2 & 0xE0) >> 5));
    BQ769_Gain_mV = BQ769_Gain / 1000.0f;
    printf("BQ769_Gain:%d\r\n", BQ769_Gain);

    BQ769x0_ReadReg(BQ_ADCOFFSET, (uint8_t *)&BQ769_Offset);
    printf("BQ769_Offset:%d\r\n", BQ769_Offset);
}

void BQ769x0_Init(void)
{
    /* 1. init soft I2C */
    I2C_Init();

    /* 2. exit SHIP mode */
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x00);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x01);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x02);
    HAL_Delay(1000);

    /* 3. wake up chip */
    BQ769x0_WakeUp();

    /* 4. diagnostic: confirm chip is responding */
    uint8_t raw_stat = 0, raw_ctrl1 = 0;
    BQ769x0_ReadReg(BQ_SYS_STAT,  &raw_stat);
    BQ769x0_ReadReg(BQ_SYS_CTRL1, &raw_ctrl1);
    printf("[Diag] SYS_STAT=0x%02X, SYS_CTRL1=0x%02X\r\n", raw_stat, raw_ctrl1);

    /* 5. read gain / offset */
    BQ769x0_GetOffset();

    /* 6. configure protection and control registers */
    Registers.SysCtrl1.SysCtrl1Byte = 0x18;   /* ADC_EN | TEMP_SEL */
    Registers.SysCtrl2.SysCtrl2Byte = 0x40;   /* CC_EN, CHG/DSG remain off */

    Registers.Protect1.Protect1Byte = 0u;   
    Registers.Protect1.Protect1Bit. RSNS = BMS_RSNS;
    Registers.Protect1.Protect1Bit.SCD_DELAY  = BMS_SCD_DELAY;
    Registers.Protect1.Protect1Bit.SCD_THRESH = BMS_SCD_THRESHOLD;

    Registers.Protect2.Protect2Byte = 0u;
    Registers.Protect2.Protect2Bit.OCD_DELAY  = BMS_OCD_DELAY;
    Registers.Protect2.Protect2Bit.OCD_THRESH = BMS_OCD_THRESHOLD;

    Registers.Protect3.Protect3Byte = 0u;
    Registers.Protect3.Protect3Bit.OV_DELAY = BQ_OV_DELAY_2s;
    Registers.Protect3.Protect3Bit.UV_DELAY = BQ_UV_DELAY_4s;

    Registers.OVTrip = (((uint16_t)((TLB_OV_PROTECT * 1000 - BQ769_Offset) / BQ769_Gain_mV)) >> 4) & 0xFF;
    Registers.UVTrip = (((uint16_t)((TLB_UV_PROTECT * 1000 - BQ769_Offset) / BQ769_Gain_mV)) >> 4) & 0xFF;
    printf("OVTrip:0x%02X, UVTrip:0x%02X\r\n", Registers.OVTrip, Registers.UVTrip);

    Registers.CCCfg = 0x19;

    /* 7. write all config registers */
    BQ769x0_WriteReg(BQ_SYS_CTRL1, Registers.SysCtrl1.SysCtrl1Byte);
    BQ769x0_WriteReg(BQ_SYS_CTRL2, Registers.SysCtrl2.SysCtrl2Byte);
    BQ769x0_WriteReg(BQ_PROTECT1,  Registers.Protect1.Protect1Byte);
    BQ769x0_WriteReg(BQ_PROTECT2,  Registers.Protect2.Protect2Byte);
    BQ769x0_WriteReg(BQ_PROTECT3,  Registers.Protect3.Protect3Byte);
    BQ769x0_WriteReg(BQ_OV_TRIP,   Registers.OVTrip);
    BQ769x0_WriteReg(BQ_UV_TRIP,   Registers.UVTrip);
    BQ769x0_WriteReg(BQ_CC_CFG,    Registers.CCCfg);

    /* 8. readback verification */
    uint8_t bq_data[8] = {0};
    if(BQ769x0_ReadRegsWithCRC(BQ_SYS_CTRL1, bq_data, 8u) != 0u)
    {
        printf("Config readback CRC error\r\n");
    }
    printf("sys_ctrl1:%02x\r\n", bq_data[0]);
    printf("sys_ctrl2:%02x\r\n", bq_data[1]);
    printf("protect1 :%02x\r\n", bq_data[2]);
    printf("protect2 :%02x\r\n", bq_data[3]);
    printf("protect3 :%02x\r\n", bq_data[4]);
    printf("ov_trip  :%02x\r\n", bq_data[5]);
    printf("uv_trip  :%02x\r\n", bq_data[6]);
    printf("cc_cfg   :%02x\r\n", bq_data[7]);
    printf("Init done\r\n");

    BQ769X0_ResultTypedef verifyResult;

    // 检查保护配置是否正确
    verifyResult = BQ769x0_VerifyProtectionConfig();

    if(verifyResult == BQ_RESULT_OK)
    {
        printf("BQ protection config verify OK\r\n");
    }
    else
    {
        printf("BQ protection config verify failed: %d\r\n",
            (int)verifyResult);

        /* 校验失败，确保MOS保持关闭 */
        BQ769x0_SetChargeMos(false);
        BQ769x0_SetDischargeMos(false);
    }
}

/*****************************************************************************
 * Sampling
 *****************************************************************************/

float BQ769x0_GetCellVoltage(uint8_t cell_num)
{
    if(cell_num < 1 || cell_num > 5) return 0.0f;

    uint8_t data[2] = {0};
    uint8_t reg_addr = BQ_VC1_HI + (cell_num - 1) * 2;
    if(BQ769x0_ReadRegsWithCRC(reg_addr, data, 2u) != 0u)
    {
        return BQ769_SampleData.CellVoltage[cell_num - 1u];
    }

    uint16_t adc_value = ((data[0] & 0x3F) << 8) | data[1];
    return (adc_value * BQ769_Gain_mV + BQ769_Offset) / 1000.0f;
}

void BQ769x0_GetAllCellVoltage(void)
{
    for(uint8_t i = 0; i < BQ_CELL_NUM; i++)
        BQ769_SampleData.CellVoltage[i] = BQ769x0_GetCellVoltage(i + 1);
}

float BQ769x0_GetBatteryVoltage(void)
{
    uint8_t data[2] = {0};
    if(BQ769x0_ReadRegsWithCRC(BQ_BAT_HI, data, 2u) != 0u)
    {
        return BQ769_SampleData.BatteryVoltage;
    }
    uint16_t adc_value = (data[0] << 8) | data[1];
    return (4 * BQ769_Gain_mV * adc_value + (5 * BQ769_Offset)) / 1000.0f;
}

float BQ769x0_GetOutputCurrent(void)
{
    uint8_t data[2] = {0};
    if(BQ769x0_ReadRegsWithCRC(BQ_CC_HI, data, 2u) != 0u)
    {
        return BQ769_SampleData.OutputCurrent;
    }
    int16_t adc_value = (int16_t)((data[0] << 8) | data[1]);
    float vol_mV = adc_value * 8.44f / 1000.0f;
    return vol_mV / 5.0f;
}

float BQ769x0_GetTemperature(void)
{
    uint8_t data[2] = {0};
    if(BQ769x0_ReadRegsWithCRC(BQ_TS1_HI, data, 2u) != 0u)
    {
        return BQ769_SampleData.TsxTemperature[0];
    }
    uint16_t adc_value = ((data[0] & 0x3F) << 8) | data[1];
    float voltage = (adc_value * 382) / 1000.0f;
    return Com_BQ769_TempChange((uint16_t)voltage) / 10.0f;
}

/*****************************************************************************
 * Control
 *****************************************************************************/

BQ769X0_ResultTypedef BQ769x0_Control_CHG_DSG(BQ769X0_ControlTypedef ControlType, BQ769X0_StateTypedef NewState)
{
    bool enable;
    
    if((NewState != BQ_STATE_ENABLE) && (NewState != BQ_STATE_DISABLE))
    {
        return BQ_RESULT_INVALID_ARG;
    }

    enable = (NewState == BQ_STATE_ENABLE);

    switch(ControlType)
    {
        case CHG_CONTROL:
            return BQ769x0_SetChargeMos(enable);

        case DSG_CONTROL:
            return BQ769x0_SetDischargeMos(enable);

        default:
            return BQ_RESULT_INVALID_ARG;
    }


}
/*
result = BQ769x0_LoadDetect(&loadPresent);

if(result == BQ_RESULT_OK)
{
     只有这里才能相信loadPresent 
}
else
{
     发生I2C或CRC错误 
}
*/
/**
 * @brief  负载检测
 * @return loadPresent
 *          有负载：loadPresent = true
 *          无负载：loadPresent = false
 */
BQ769X0_ResultTypedef BQ769x0_LoadDetect(bool *loadPresent)
{
    uint8_t sysCtrl1;
    uint8_t result;

    if(loadPresent == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }
    /* 默认为未检测到负载 */
    *loadPresent = false;
    /* 读取真实SYS_CTRL1 */
    result = BQ769x0_ReadReg(BQ_SYS_CTRL1, &sysCtrl1);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    *loadPresent = ((sysCtrl1 & BQ_SYS_CTRL1_LOAD_PRESENT) != 0u);
    return BQ_RESULT_OK;
}

void BQ769x0_EnterShipMode(void)
{
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x00);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x01);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x02);
}

BQ769X0_ResultTypedef BQ769x0_CellBalanceControl(
    BQ769X0_CellIndexTypedef CellIndex,
    BQ769X0_StateTypedef NewState)
{
    uint8_t cellMask = (uint8_t)CellIndex & 0x1Fu;
    uint8_t cellBalValue;
    uint8_t verifyValue;
    uint8_t result;

    if((NewState != BQ_STATE_ENABLE) &&
       (NewState != BQ_STATE_DISABLE))
    {
        return BQ_RESULT_INVALID_ARG;
    }

    /*
     * Read the real register instead of relying on a software mirror.
     * DEVICE_XREADY can clear CELLBAL1 inside the AFE.
     */
    if((NewState == BQ_STATE_DISABLE) &&
       (cellMask == 0x1Fu))
    {
        cellBalValue = 0u;
    }
    else
    {
        result = BQ769x0_ReadReg(BQ_CELLBAL1, &cellBalValue);
        if(result != 0u)
        {
            return BQ769x0_ConvertResult(result);
        }
    }

    if(NewState == BQ_STATE_ENABLE)
    {
        cellBalValue |= cellMask;
    }
    else if(NewState == BQ_STATE_DISABLE)
    {
        cellBalValue &= (uint8_t)(~cellMask);
    }

    result = BQ769x0_WriteReg(BQ_CELLBAL1, cellBalValue);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    result = BQ769x0_ReadReg(BQ_CELLBAL1, &verifyValue);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if((verifyValue & 0x1Fu) != (cellBalValue & 0x1Fu))
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    return BQ_RESULT_OK;
}

void BQ769X0_SCDDelaySet(BQ769X0_SCDDelayTypedef SCDDelay)
{
    Registers.Protect1.Protect1Bit.SCD_DELAY = SCDDelay;
    BQ769x0_WriteReg(BQ_PROTECT1, Registers.Protect1.Protect1Byte);
}

void BQ769X0_OCDDelaySet(BQ769X0_OCDDelayTypedef OCDDelay)
{
    Registers.Protect2.Protect2Bit.OCD_DELAY = OCDDelay;
    BQ769x0_WriteReg(BQ_PROTECT2, Registers.Protect2.Protect2Byte);
}

void BQ769X0_UVDelaySet(BQ769X0_UVDelayTypedef UVDelay)
{
    Registers.Protect3.Protect3Bit.UV_DELAY = UVDelay;
    BQ769x0_WriteReg(BQ_PROTECT3, Registers.Protect3.Protect3Byte);
}

void BQ769X0_OVDelaySet(BQ769X0_OVDelayTypedef OVDelay)
{
    Registers.Protect3.Protect3Bit.OV_DELAY = OVDelay;
    BQ769x0_WriteReg(BQ_PROTECT3, Registers.Protect3.Protect3Byte);
}

void BQ769X0_UVPThresholdSet(uint16_t UVPThreshold_mv)
{
    Registers.UVTrip = ((uint16_t)((UVPThreshold_mv - BQ769_Offset) / BQ769_Gain_mV) >> 4) & 0xFF;
    BQ769x0_WriteReg(BQ_UV_TRIP, Registers.UVTrip);
}

void BQ769X0_OVPThresholdSet(uint16_t OVPThreshold_mv)
{
    Registers.OVTrip = ((uint16_t)((OVPThreshold_mv - BQ769_Offset) / BQ769_Gain_mV) >> 4) & 0xFF;
    BQ769x0_WriteReg(BQ_OV_TRIP, Registers.OVTrip);
}

/*
@brief: 读取SYS_STAT
*/
BQ769X0_ResultTypedef BQ769x0_ReadSysStat(uint8_t *status)
{
    uint8_t result;

    if(status == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_ReadReg(BQ_SYS_STAT, status);

    return BQ769x0_ConvertResult(result);
}

/*
@brief: 写1清除SYS_STAT
*/
BQ769X0_ResultTypedef BQ769x0_ClearSysStat(uint8_t mask)
{
    uint8_t validMask;
    uint8_t result;

    validMask = mask & (BQ_SYS_STAT_FAULT_MASK | BQ_SYS_STAT_CC_READY);

    if(validMask == 0u)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_WriteReg(BQ_SYS_STAT, validMask);

    return BQ769x0_ConvertResult(result);
}

/*
@brief: 读取SYS_CTRL2
*/
BQ769X0_ResultTypedef BQ769x0_ReadSysCtrl2(uint8_t *value)
{
    uint8_t result;

    if(value == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, value);

    return BQ769x0_ConvertResult(result);
}

/*
@brief: 控制CHG MOS
*/
BQ769X0_ResultTypedef BQ769x0_SetChargeMos(bool enable)
{
    uint8_t value;
    uint8_t verifyValue;
    uint8_t result;

    /* 先读取芯片中的真实SYS_CTRL2 */
    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, &value);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if(enable)
    {
        value |= BQ_SYS_CTRL2_CHG_ON;
    }
    else
    {
        value &= (uint8_t)(~BQ_SYS_CTRL2_CHG_ON);
    }

    /* 写入修改后的值 */
    result = BQ769x0_WriteReg(BQ_SYS_CTRL2, value);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    /* 重新读回确认 */
    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, &verifyValue);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if(enable)
    {
        if((verifyValue & BQ_SYS_CTRL2_CHG_ON) == 0u)
        {
            return BQ_RESULT_VERIFY_ERROR;
        }
    }
    else
    {
        if((verifyValue & BQ_SYS_CTRL2_CHG_ON) != 0u)
        {
            return BQ_RESULT_VERIFY_ERROR;
        }
    }

    return BQ_RESULT_OK;
}

/*
@brief: 控制DSG MOS
*/
BQ769X0_ResultTypedef BQ769x0_SetDischargeMos(bool enable)
{
    uint8_t value;
    uint8_t verifyValue;
    uint8_t result;

    /* 读取真实SYS_CTRL2 */
    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, &value);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if(enable)
    {
        value |= BQ_SYS_CTRL2_DSG_ON;
    }
    else
    {
        value &= (uint8_t)(~BQ_SYS_CTRL2_DSG_ON);
    }

    result = BQ769x0_WriteReg(BQ_SYS_CTRL2, value);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, &verifyValue);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if(enable)
    {
        if((verifyValue & BQ_SYS_CTRL2_DSG_ON) == 0u)
        {
            return BQ_RESULT_VERIFY_ERROR;
        }
    }
    else
    {
        if((verifyValue & BQ_SYS_CTRL2_DSG_ON) != 0u)
        {
            return BQ_RESULT_VERIFY_ERROR;
        }
    }

    return BQ_RESULT_OK;
}

/*
@brief: Force CHG and DSG off without a read-before-write dependency.
@note: 0x40 keeps CC_EN enabled and clears CHG_ON/DSG_ON.
*/
BQ769X0_ResultTypedef BQ769x0_ForceBothMosOff(void)
{
    uint8_t verifyValue;
    uint8_t result;

    result = BQ769x0_WriteReg(BQ_SYS_CTRL2, 0x40u);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    result = BQ769x0_ReadReg(BQ_SYS_CTRL2, &verifyValue);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if((verifyValue & (BQ_SYS_CTRL2_CHG_ON |
                       BQ_SYS_CTRL2_DSG_ON)) != 0u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if((verifyValue & 0xFCu) != 0x40u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    return BQ_RESULT_OK;
}

/*
@brief: 验证保护配置是否正确
*/
BQ769X0_ResultTypedef BQ769x0_VerifyProtectionConfig(void)
{
    uint8_t data[8];
    uint8_t result;

    uint8_t expectedProtect1;
    uint8_t expectedProtect2;
    uint8_t expectedProtect3;

    expectedProtect1 =
        (uint8_t)((BMS_RSNS << 7) |
                  (BMS_SCD_DELAY << 3) |
                   BMS_SCD_THRESHOLD);

    expectedProtect2 =
        (uint8_t)((BMS_OCD_DELAY << 4) |
                   BMS_OCD_THRESHOLD);

    expectedProtect3 =
        (uint8_t)((BQ_UV_DELAY_4s << 6) |
                  (BQ_OV_DELAY_2s << 4));

    /*
     * 从SYS_CTRL1开始连续读取：
     *
     * data[0] = SYS_CTRL1
     * data[1] = SYS_CTRL2
     * data[2] = PROTECT1
     * data[3] = PROTECT2
     * data[4] = PROTECT3
     * data[5] = OV_TRIP
     * data[6] = UV_TRIP
     * data[7] = CC_CFG
     */
    result = BQ769x0_ReadRegsWithCRC(
        BQ_SYS_CTRL1,
        data,
        8u);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    if(data[0] != 0x18u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    /*
     * 忽略CHG_ON和DSG_ON，只检查高6位。
     * 正常应为CC_EN=1，其余控制位为0。
     */
    if((data[1] & 0xFCu) != 0x40u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[2] != expectedProtect1)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[3] != expectedProtect2)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[4] != expectedProtect3)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[5] != Registers.OVTrip)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[6] != Registers.UVTrip)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    if(data[7] != 0x19u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    return BQ_RESULT_OK;
}
