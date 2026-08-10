#include "dri_soft_i2c_bq769x0.h"

static uint16_t BQ769_Gain;
static float    BQ769_Gain_mV;
static int8_t   BQ769_Offset;

static RegisterGroup Registers = {0};

/**
 * @brief 将底层读取返回值转换为BQ769x0枚举结果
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

/**
 * @brief 计算BQ769X0 CRC?8校验值，多项式0x07
 */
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

/**
 * @brief 带CRC校验的多字节寄存器写入
 */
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

/**
 * @brief 单字节寄存器写入
 */
uint8_t BQ769x0_WriteReg(uint8_t regAddr, uint8_t data)
{
    return BQ769x0_WriteRegsWithCRC(regAddr, &data, 1u);
}

uint8_t BQ769x0_WriteRegWithCRC(uint8_t regAddr, uint8_t data)
{
    return BQ769x0_WriteReg(regAddr, data);
}

/**
 * @brief 带CRC校验读取多个寄存器
 */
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

/**
 * @brief 读取单字节寄存器
 */
uint8_t BQ769x0_ReadReg(uint8_t regAddr, uint8_t *data)
{
    return BQ769x0_ReadRegsWithCRC(regAddr, data, 1u);
}

uint8_t BQ769x0_ReadRegWithCRC(uint8_t regAddr, uint8_t *data)
{
    return BQ769x0_ReadReg(regAddr, data);
}

/**
 * @brief 重复读取两次寄存器做数值校验，失败自动重试
 */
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

/**
 * @brief BQ769X0硬件引脚唤醒
 */
void BQ769x0_WakeUp(void)
{
    HAL_GPIO_WritePin(BQ_WakeUp_GPIO_Port, BQ_WakeUp_Pin, GPIO_PIN_SET);
    HAL_Delay(100);
    HAL_GPIO_WritePin(BQ_WakeUp_GPIO_Port, BQ_WakeUp_Pin, GPIO_PIN_RESET);
    HAL_Delay(1000);
}

/**
 * @brief 读取ADC增益以及电压偏移校准参数
 */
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

/**
 * @brief BQ769x0芯片初始化
 */
void BQ769x0_Init(void)
{
    /* 1.初始化软件I2C */
    I2C_Init();

    /* 2.退出SHIP休眠模式 */
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x00);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x01);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x02);
    HAL_Delay(1000);

    /* 3.硬件引脚唤醒芯片 */
    BQ769x0_WakeUp();

    /* 4.通讯检测，确认芯片正常应答 */
    uint8_t raw_stat = 0, raw_ctrl1 = 0;
    BQ769x0_ReadReg(BQ_SYS_STAT,  &raw_stat);
    BQ769x0_ReadReg(BQ_SYS_CTRL1, &raw_ctrl1);
    printf("[Diag] SYS_STAT=0x%02X, SYS_CTRL1=0x%02X\r\n", raw_stat, raw_ctrl1);

    /* 5.读取ADC增益、偏移校准值 */
    BQ769x0_GetOffset();

    /* 6.配置保护与控制寄存器缓存 */
    Registers.SysCtrl1.SysCtrl1Byte = 0x18;   /* ADC_EN | TEMP_SEL */
    Registers.SysCtrl2.SysCtrl2Byte = 0x40;   /* CC_EN, 充电放电MOS暂时关闭 */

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

    /* 7.写入全部配置寄存器 */
    BQ769x0_WriteReg(BQ_SYS_CTRL1, Registers.SysCtrl1.SysCtrl1Byte);
    BQ769x0_WriteReg(BQ_SYS_CTRL2, Registers.SysCtrl2.SysCtrl2Byte);
    BQ769x0_WriteReg(BQ_PROTECT1,  Registers.Protect1.Protect1Byte);
    BQ769x0_WriteReg(BQ_PROTECT2,  Registers.Protect2.Protect2Byte);
    BQ769x0_WriteReg(BQ_PROTECT3,  Registers.Protect3.Protect3Byte);
    BQ769x0_WriteReg(BQ_OV_TRIP,   Registers.OVTrip);
    BQ769x0_WriteReg(BQ_UV_TRIP,   Registers.UVTrip);
    BQ769x0_WriteReg(BQ_CC_CFG,    Registers.CCCfg);

    /* 8.回读校验配置 */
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

    //校验保护参数配置是否写入成功
    verifyResult = BQ769x0_VerifyProtectionConfig();

    if(verifyResult == BQ_RESULT_OK)
    {
        printf("BQ protection config verify OK\r\n");
    }
    else
    {
        printf("BQ protection config verify failed: %d\r\n",
               (int)verifyResult);

        //配置校验失败，关闭充放电MOS管
        BQ769x0_SetChargeMos(false);
        BQ769x0_SetDischargeMos(false);
    }
}

/*****************************************************************************
 *  电压、电流、温度采样接口
 *****************************************************************************/

/**
 * @brief 获取指定单体电芯电压
 * @param cell_num 电芯编号，范围1到BQ_CELL_NUM
 * @param cellVoltage 返回单体电压，单位V
 */
BQ769X0_ResultTypedef BQ769x0_GetCellVoltage(uint8_t cell_num,float *cellVoltage)
{
    uint8_t data[2] = {0};
    uint8_t reg_addr;
    uint8_t result;
    uint16_t adc_value;

    if((cellVoltage == NULL) || (cell_num < 1u) || (cell_num > BQ_CELL_NUM))
    {
        return BQ_RESULT_INVALID_ARG;
    }

    reg_addr = (uint8_t)(BQ_VC1_HI + (cell_num - 1u) * 2u);

    result = BQ769x0_ReadRegsWithCRC(reg_addr,data,2u);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    adc_value =((uint16_t)(data[0] & 0x3Fu) << 8u) | (uint16_t)data[1];

    *cellVoltage = (adc_value * BQ769_Gain_mV + BQ769_Offset) / 1000.0f;

    return BQ_RESULT_OK;
}

/**
 * @brief 一次读取全部单体电芯电压
 */
BQ769X0_ResultTypedef BQ769x0_GetAllCellVoltage(float cellVoltage[BQ_CELL_NUM])
{
    uint8_t i;
    BQ769X0_ResultTypedef result;

    if(cellVoltage == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    for(i = 0u; i < BQ_CELL_NUM; i++)
    {
        result = BQ769x0_GetCellVoltage(i + 1u,&cellVoltage[i]);

        if(result != BQ_RESULT_OK)
        {
            return result;
        }
    }

    return BQ_RESULT_OK;
}

/**
 * @brief 获取电池包总电压
 */
BQ769X0_ResultTypedef BQ769x0_GetBatteryVoltage(float *batteryVoltage)
{
    uint8_t data[2] = {0};
    uint8_t result;
    uint16_t adc_value;

    if(batteryVoltage == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_ReadRegsWithCRC(BQ_BAT_HI,data,2u);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    adc_value = ((uint16_t)data[0] << 8u) | (uint16_t)data[1];

    *batteryVoltage = (4.0f * BQ769_Gain_mV * adc_value + 5.0f * BQ769_Offset) / 1000.0f;

    return BQ_RESULT_OK;
}

/**
 * @brief 获取回路电流
 */
BQ769X0_ResultTypedef BQ769x0_GetOutputCurrent(float *outputCurrent)
{
    uint8_t data[2] = {0};
    uint8_t result;
    int16_t adc_value;
    float vol_mV;

    if(outputCurrent == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_ReadRegsWithCRC(BQ_CC_HI,data,2u);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    adc_value =(int16_t)(((uint16_t)data[0] << 8u) | (uint16_t)data[1]);

    vol_mV = adc_value * 8.44f / 1000.0f;
    *outputCurrent = vol_mV / 5.0f;

    return BQ_RESULT_OK;
}

/**
 * @brief 获取TS1外接NTC温度
 */
BQ769X0_ResultTypedef BQ769x0_GetTemperature(float *temperature)
{
    uint8_t data[2] = {0};
    uint8_t result;
    uint16_t adc_value;
    float voltage;

    if(temperature == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }

    result = BQ769x0_ReadRegsWithCRC(BQ_TS1_HI,data,2u);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    adc_value = ((uint16_t)(data[0] & 0x3Fu) << 8u) | (uint16_t)data[1];

    voltage = adc_value * 382.0f / 1000.0f;

    *temperature = Com_BQ769_TempChange((uint16_t)voltage) / 10.0f;

    return BQ_RESULT_OK;
}

/*****************************************************************************
 * 充放电MOS、均衡、保护阈值控制接口
 *****************************************************************************/

/**
 * @brief 开启/关闭充电或者放电MOS管
 */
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

/**
 * @brief 负载检测，检测外部是否接入负载
 * @param loadPresent 返回负载状态；true?存在负载，false?无负载
 */
BQ769X0_ResultTypedef BQ769x0_LoadDetect(bool *loadPresent)
{
    uint8_t sysCtrl1;
    uint8_t result;

    if(loadPresent == NULL)
    {
        return BQ_RESULT_INVALID_ARG;
    }
    /* 默认判定为无外接负载 */
    *loadPresent = false;
    /* 读取SYS_CTRL1寄存器 */
    result = BQ769x0_ReadReg(BQ_SYS_CTRL1, &sysCtrl1);

    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    *loadPresent = ((sysCtrl1 & BQ_SYS_CTRL1_LOAD_PRESENT) != 0u);
    return BQ_RESULT_OK;
}

/**
 * @brief 芯片进入SHIP休眠模式
 */
void BQ769x0_EnterShipMode(void)
{
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x00);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x01);
    BQ769x0_WriteReg(BQ_SYS_CTRL1, 0x02);
}

/**
 * @brief 单节电芯均衡开关控制
 */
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
     * 读取真实寄存器数值，不依赖软件缓存；
     * XREADY事件会清空CELLBAL1均衡寄存器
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

/**
 * @brief 设置短路保护SCD延时
 */
void BQ769x0_SCDDelaySet(BQ769X0_SCDDelayTypedef SCDDelay)
{
    Registers.Protect1.Protect1Bit.SCD_DELAY = SCDDelay;
    BQ769x0_WriteReg(BQ_PROTECT1, Registers.Protect1.Protect1Byte);
}

/**
 * @brief 设置过流保护OCD延时
 */
void BQ769x0_OCDDelaySet(BQ769X0_OCDDelayTypedef OCDDelay)
{
    Registers.Protect2.Protect2Bit.OCD_DELAY = OCDDelay;
    BQ769x0_WriteReg(BQ_PROTECT2, Registers.Protect2.Protect2Byte);
}

/**
 * @brief 设置欠压保护UV延时
 */
void BQ769x0_UVDelaySet(BQ769X0_UVDelayTypedef UVDelay)
{
    Registers.Protect3.Protect3Bit.UV_DELAY = UVDelay;
    BQ769x0_WriteReg(BQ_PROTECT3, Registers.Protect3.Protect3Byte);
}

/**
 * @brief 设置过压保护OV延时
 */
void BQ769x0_OVDelaySet(BQ769X0_OVDelayTypedef OVDelay)
{
    Registers.Protect3.Protect3Bit.OV_DELAY = OVDelay;
    BQ769x0_WriteReg(BQ_PROTECT3, Registers.Protect3.Protect3Byte);
}

/**
 * @brief 更新欠压保护阈值
 */
void BQ769x0_UVPThresholdSet(uint16_t UVPThreshold_mv)
{
    Registers.UVTrip = ((uint16_t)((UVPThreshold_mv - BQ769_Offset) / BQ769_Gain_mV) >> 4) & 0xFF;
    BQ769x0_WriteReg(BQ_UV_TRIP, Registers.UVTrip);
}

/**
 * @brief 更新过压保护阈值
 */
void BQ769x0_OVPThresholdSet(uint16_t OVPThreshold_mv)
{
    Registers.OVTrip = ((uint16_t)((OVPThreshold_mv - BQ769_Offset) / BQ769_Gain_mV) >> 4) & 0xFF;
    BQ769x0_WriteReg(BQ_OV_TRIP, Registers.OVTrip);
}

/**
 * @brief 读取系统状态寄存器 SYS_STAT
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

/**
 * @brief 向SYS_STAT写入1清除对应故障标志位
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

/**
 * @brief 读取SYS_CTRL2控制寄存器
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

/**
 * @brief 开启/关闭充电MOS管
 */
BQ769X0_ResultTypedef BQ769x0_SetChargeMos(bool enable)
{
    uint8_t value;
    uint8_t verifyValue;
    uint8_t result;

    //读取当前SYS_CTRL2寄存器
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

    //写入更新后的寄存器数值
    result = BQ769x0_WriteReg(BQ_SYS_CTRL2, value);
    if(result != 0u)
    {
        return BQ769x0_ConvertResult(result);
    }

    //回读校验是否设置成功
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

/**
 * @brief 开启/关闭放电MOS管
 */
BQ769X0_ResultTypedef BQ769x0_SetDischargeMos(bool enable)
{
    uint8_t value;
    uint8_t verifyValue;
    uint8_t result;

    //读取当前SYS_CTRL2寄存器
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

/**
 * @brief 强制关闭充放电MOS管，保持库仑计CC?EN开启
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

/**
 * @brief 校验全部保护寄存器配置是否写入正确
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
     * 从SYS_CTRL1起始连续读取8个寄存器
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

    //忽略负载检测位，校验SYS_CTRL1基础配置
    if((data[0] & (uint8_t)(~BQ_SYS_CTRL1_LOAD_PRESENT)) != 0x18u)
    {
        return BQ_RESULT_VERIFY_ERROR;
    }

    /*
     * CHG_ON、DSG_ON默认关闭；只校验CC_EN位(bit6=0x40)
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
