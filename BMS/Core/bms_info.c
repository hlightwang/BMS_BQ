#include "bms_info.h"
#include "usart.h"
#include "bms_monitor.h"
#include "dri_soft_i2c_bq769x0.h"
#include "bms_analysis.h"
#include "bms_energy.h"

extern BMS_AnalysisDataTypedef BMS_AnalysisData;
extern BMS_EnergyDataTypedef   BMS_EnergyData;

/*
 * UART upload frame format (32 bytes total, little-endian):
 *
 * [A5][5A][01][19] [D0..D24] [CHK] [0D][0A]
 *  HDR1 HDR2 CMD   LEN       25B data  XOR  END
 *
 * Data area (25 bytes):
 *  Offset  Size  Field              Encoding
 *   0-1     2    Total voltage      uint16 x100, unit 0.01V
 *   2       1    Cell 1 index       uint8
 *   3-4     2    Cell 1 voltage     uint16 x1000, unit 0.001V
 *   5       1    Cell 2 index       uint8
 *   6-7     2    Cell 2 voltage     uint16 x1000, unit 0.001V
 *   8       1    Cell 3 index       uint8
 *   9-10    2    Cell 3 voltage     uint16 x1000, unit 0.001V
 *   11      1    Cell 4 index       uint8
 *   12-13   2    Cell 4 voltage     uint16 x1000, unit 0.001V
 *   14      1    Cell 5 index       uint8
 *   15-16   2    Cell 5 voltage     uint16 x1000, unit 0.001V
 *   17      1    SOC                uint8, 0~100 (%)
 *   18      1    Balance enable     uint8, 0=ON 1=OFF (BMS_STATE enum)
 *   19-20   2    Balance cell flags uint16, bit0=cell1, bit1=cell2, ...
 *   21-22   2    Current            int16 x100, unit 0.01A (pos=chg, neg=dsg)
 *   23-24   2    Temperature        int16 x10, unit 0.1 degC
 *
 * CHK = XOR of all 25 data bytes
 */

#define BMS_FRAME_HEADER1   0xA5u
#define BMS_FRAME_HEADER2   0x5Au
#define BMS_FRAME_CMD       0x01u
#define BMS_FRAME_END1      0x0Du
#define BMS_FRAME_END2      0x0Au
#define BMS_DATA_LEN        25u
#define BMS_FRAME_LEN       32u  /* 2+1+1+25+1+2 */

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

    /* SOC: uint8, 0~100% */
    d[17] = (uint8_t)(BMS_AnalysisData.SOCMin * 100.0f);

    /* balance enable: 0=ON, 1=OFF (matches BMS_STATE enum) */
    d[18] = (uint8_t)BMS_GlobalParam.Balance;

    /* balance cell flags: uint16, bit0=cell1, ... */
    uint16_t balFlags = (uint16_t)BMS_EnergyData.BalanceRecord;
    d[19] = (uint8_t)(balFlags & 0xFFu);
    d[20] = (uint8_t)(balFlags >> 8u);

    /* current: int16, x100, 0.01A */
    int16_t current = (int16_t)(BQ769_SampleData.OutputCurrent * 100.0f);
    d[21] = (uint8_t)((uint16_t)current & 0xFFu);
    d[22] = (uint8_t)((uint16_t)current >> 8u);

    /* temperature: int16, x10, 0.1 degC */
    int16_t temp = (int16_t)(BQ769_SampleData.TsxTemperature[0] * 10.0f);
    d[23] = (uint8_t)((uint16_t)temp & 0xFFu);
    d[24] = (uint8_t)((uint16_t)temp >> 8u);

    /* XOR checksum over 25 data bytes */
    for (i = 0; i < BMS_DATA_LEN; i++)
    {
        chk ^= d[i];
    }

    /* assemble frame header and tail */
    frame[0]  = BMS_FRAME_HEADER1;
    frame[1]  = BMS_FRAME_HEADER2;
    frame[2]  = BMS_FRAME_CMD;
    frame[3]  = BMS_DATA_LEN;
    frame[29] = chk;
    frame[30] = BMS_FRAME_END1;
    frame[31] = BMS_FRAME_END2;

    HAL_UART_Transmit(&huart1, frame, BMS_FRAME_LEN, 100);
}
