#include "bms_info.h"
#include "usart.h"
#include "bms_monitor.h"
#include "dri_soft_i2c_bq769x0.h"
#include "bms_analysis.h"
#include "bms_energy.h"

extern BMS_AnalysisDataTypedef BMS_AnalysisData;
extern BMS_EnergyDataTypedef   BMS_EnergyData;
extern uint8_t Count;

/*
 * UART upload frame format (34 bytes total, little-endian):
 *
 * [A5][5A][01][1B] [D0..D26] [CHK] [0D][0A]
 *  HDR1 HDR2 CMD   LEN       27B data  XOR  END
 *
 * Data area (27 bytes):
 *  Offset  Size  Field              Encoding
 *   0-1     2    Total voltage      uint16 x100, unit 0.01V
 *   2-16   15    Cell index/voltage 5 x (uint8 index + uint16 x1000)
 *   17-18   2    SOC                uint16 x100, unit 0.01%
 *   19      1    Balance state      0=off, 1=waiting, 2=recovery, 3=active
 *   20-21   2    Balance cell flags uint16, bit0=cell1, bit1=cell2, ...
 *   22-23   2    Current            int16, unit 1mA (pos=chg, neg=dsg)
 *   24-25   2    Temperature        int16 x10, unit 0.1 degC
 *   26      1    SOC mode           0=OCV, 1=AH integration, 2=reserved
 *
 * CHK = XOR of all 27 data bytes
 */

#define BMS_FRAME_HEADER1   0xA5u
#define BMS_FRAME_HEADER2   0x5Au
#define BMS_FRAME_CMD       0x01u
#define BMS_FRAME_END1      0x0Du
#define BMS_FRAME_END2      0x0Au
#define BMS_DATA_LEN        27u
#define BMS_FRAME_LEN       34u  /* 2+1+1+27+1+2 */

void BMS_INFO_SendData(void)
{
    uint8_t frame[BMS_FRAME_LEN];
    uint8_t *d = &frame[4];  /* pointer to data area start */
    uint8_t  chk = 0;
    uint8_t  i;

    /* total voltage: uint16, x100, 0.01V */
    uint16_t totalVolt = (uint16_t)(BQ769_SampleData.BatteryVoltage * 100.0f);
    d[0] = (uint8_t)(totalVolt & 0xFFu);
    d[1] = (uint8_t)(totalVolt >> 8u);

    /* cell voltages: 5 cells, each = 1B index + 2B voltage */
    for (i = 0; i < BQ_CELL_NUM; i++)
    {
        uint16_t cellVolt = (uint16_t)(BMS_MonitorData.ProcessCellVoltage[i].CellVoltage * 1000.0f);
        d[2u + i * 3u] = BMS_MonitorData.ProcessCellVoltage[i].CellNumber;
        d[3u + i * 3u] = (uint8_t)(cellVolt & 0xFFu);
        d[4u + i * 3u] = (uint8_t)(cellVolt >> 8u);
    }
    /* d[2..16] = 15 bytes */

    /* SOC: uint16 x100, 0.01% */
    uint8_t socMode = (Count > 20u) ? 1u : 0u;
    float socPercent = (socMode == 0u) ? BMS_AnalysisData.SOCMin : BMS_AnalysisData.SOC0;
    if (socPercent < 0.0f)   socPercent = 0.0f;
    if (socPercent > 100.0f) socPercent = 100.0f;
    uint16_t soc = (uint16_t)(socPercent * 100.0f);
    d[17] = (uint8_t)(soc & 0xFFu);
    d[18] = (uint8_t)(soc >> 8u);

    /* balance state: 0=off, 1=waiting, 2=recovery, 3=active */
    d[19] = BMS_EnergyGetBalanceState();

    /* balance cell flags: uint16, bit0=cell1, ... */
    uint16_t balFlags = (uint16_t)BMS_EnergyData.BalanceRecord;
    d[20] = (uint8_t)(balFlags & 0xFFu);
    d[21] = (uint8_t)(balFlags >> 8u);

    /* current: int16, unit 1mA */
    float currentMa = BQ769_SampleData.OutputCurrent * 1000.0f;
    if (currentMa > 32767.0f)  currentMa = 32767.0f;
    if (currentMa < -32768.0f) currentMa = -32768.0f;
    int16_t current = (int16_t)currentMa;
    d[22] = (uint8_t)((uint16_t)current & 0xFFu);
    d[23] = (uint8_t)((uint16_t)current >> 8u);

    /* temperature: int16 x10, 0.1 degC */
    int16_t temp = (int16_t)(BQ769_SampleData.TsxTemperature[0] * 10.0f);
    d[24] = (uint8_t)((uint16_t)temp & 0xFFu);
    d[25] = (uint8_t)((uint16_t)temp >> 8u);

    /* SOC mode */
    d[26] = socMode;

    /* XOR checksum over 27 data bytes */
    for (i = 0; i < BMS_DATA_LEN; i++)
    {
        chk ^= d[i];
    }

    /* assemble frame header and tail */
    frame[0]  = BMS_FRAME_HEADER1;
    frame[1]  = BMS_FRAME_HEADER2;
    frame[2]  = BMS_FRAME_CMD;
    frame[3]  = BMS_DATA_LEN;
    frame[31] = chk;
    frame[32] = BMS_FRAME_END1;
    frame[33] = BMS_FRAME_END2;

    HAL_UART_Transmit(&huart1, frame, BMS_FRAME_LEN, 100);
}
