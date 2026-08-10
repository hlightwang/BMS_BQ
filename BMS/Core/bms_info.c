#include "bms_info.h"
#include "usart.h"
#include "bms_monitor.h"
#include "dri_soft_i2c_bq769x0.h"
#include "bms_analysis.h"
#include "bms_energy.h"
#include "bms_fault.h"
#include "bms_power.h"

extern BMS_AnalysisDataTypedef BMS_AnalysisData;
extern BMS_EnergyDataTypedef   BMS_EnergyData;
extern uint32_t Count;

/*
 * UART upload frame format (61 bytes total, little-endian):
 *
 * [A5][5A][01][36] [D0..D53] [CHK] [0D][0A]
 *  HDR1 HDR2 CMD   LEN       54B data  XOR  END
 *
 * Data area (54 bytes):
 *  Offset  Size  Field              Encoding
 *   0-1     2    Total voltage      uint16 x100, unit 0.01V
 *   2-16   15    Cell index/voltage 5 x (uint8 index + uint16 x1000)
 *   17-18   2    SOC                uint16 x100, unit 0.01%
 *   19      1    Balance state      0=off, 1=waiting, 2=recovery, 3=active
 *   20-21   2    Balance cell flags uint16, bit0=cell1, bit1=cell2, ...
 *   22-23   2    Current            int16, unit 1mA (pos=chg, neg=dsg)
 *   24-25   2    Temperature        int16 x10, unit 0.1 degC
 *   26      1    SOC mode           0=OCV, 1=AH integration, 2=reserved
 *   27-30   4    Active faults      uint32 bitmap
 *   31-34   4    Latched faults     uint32 bitmap
 *   35      1    Fault level        BMS_FaultLevelTypedef
 *   36      1    AFE ready          0=not ready, 1=ready
 *   37      1    Charge MOS state   0=off, 1=on, 2=unknown
 *   38      1    Discharge MOS state 0=off, 1=on, 2=unknown
 *   39      1    Permission flags   bit0=charge, bit1=discharge, bit2=balance
 *   40      1    Last SYS_STAT      raw BQ76920 register value
 *   41      1    Last comm result   BQ769X0_ResultTypedef
 *   42-43   2    Comm fail count    uint16
 *   44-45   2    Comm recover count uint16
 *   46-49   4    Total I2C errors   uint32
 *   50-53   4    Total CRC errors   uint32
 *
 * CHK = XOR of all 54 data bytes
 */

#define BMS_FRAME_HEADER1   0xA5u
#define BMS_FRAME_HEADER2   0x5Au
#define BMS_FRAME_CMD       0x01u
#define BMS_FRAME_END1      0x0Du
#define BMS_FRAME_END2      0x0Au
#define BMS_DATA_LEN        55u
#define BMS_FRAME_LEN       (BMS_DATA_LEN + 7u)

void BMS_INFO_SendData(void)
{
    uint8_t frame[BMS_FRAME_LEN];
    uint8_t *d = &frame[4];  /* pointer to data area start */
    uint8_t  chk = 0;
    uint8_t  i;
    uint8_t  permissionFlags = 0u;
    BMS_FaultStatusTypedef faultStatus = {0};

    /* total voltage: uint16, x100, 0.01V */
    uint16_t totalVolt = (uint16_t)(BMS_MonitorData.BatteryVoltage * 100.0f);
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
    float socPercent = BMS_AnalysisData.SOC;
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
    float currentMa = BMS_MonitorData.OutputCurrent * 1000.0f;
    if (currentMa > 32767.0f)  currentMa = 32767.0f;
    if (currentMa < -32768.0f) currentMa = -32768.0f;
    int16_t current = (int16_t)currentMa;
    d[22] = (uint8_t)((uint16_t)current & 0xFFu);
    d[23] = (uint8_t)((uint16_t)current >> 8u);

    /* temperature: int16 x10, 0.1 degC */
    int16_t temp = (int16_t)(BMS_MonitorData.CellTemp[0] * 10.0f);
    d[24] = (uint8_t)((uint16_t)temp & 0xFFu);
    d[25] = (uint8_t)((uint16_t)temp >> 8u);

    /* SOC mode */
    d[26] = (uint8_t)BMS_AnalysisData.SocMode;

    /* Fault status uses one mutex-protected snapshot for a coherent frame. */
    BMS_FaultGetStatus(&faultStatus);

    d[27] = (uint8_t)(faultStatus.ActiveFaults & 0xFFu);
    d[28] = (uint8_t)((faultStatus.ActiveFaults >> 8u) & 0xFFu);
    d[29] = (uint8_t)((faultStatus.ActiveFaults >> 16u) & 0xFFu);
    d[30] = (uint8_t)((faultStatus.ActiveFaults >> 24u) & 0xFFu);

    d[31] = (uint8_t)(faultStatus.LatchedFaults & 0xFFu);
    d[32] = (uint8_t)((faultStatus.LatchedFaults >> 8u) & 0xFFu);
    d[33] = (uint8_t)((faultStatus.LatchedFaults >> 16u) & 0xFFu);
    d[34] = (uint8_t)((faultStatus.LatchedFaults >> 24u) & 0xFFu);

    d[35] = (uint8_t)faultStatus.FaultLevel;
    d[36] = faultStatus.AfeReady ? 1u : 0u;
    d[37] = (uint8_t)faultStatus.ChargeMosState;
    d[38] = (uint8_t)faultStatus.DischargeMosState;

    if(faultStatus.ChargeAllowed)
    {
        permissionFlags |= (1u << 0);
    }
    if(faultStatus.DischargeAllowed)
    {
        permissionFlags |= (1u << 1);
    }
    if(faultStatus.BalanceAllowed)
    {
        permissionFlags |= (1u << 2);
    }
    d[39] = permissionFlags;
    d[40] = faultStatus.LastSysStat;
    d[41] = (uint8_t)faultStatus.LastCommResult;

    d[42] = (uint8_t)(faultStatus.CommFailCount & 0xFFu);
    d[43] = (uint8_t)(faultStatus.CommFailCount >> 8u);
    d[44] = (uint8_t)(faultStatus.CommRecoverCount & 0xFFu);
    d[45] = (uint8_t)(faultStatus.CommRecoverCount >> 8u);

    d[46] = (uint8_t)(faultStatus.TotalI2cErrors & 0xFFu);
    d[47] = (uint8_t)((faultStatus.TotalI2cErrors >> 8u) & 0xFFu);
    d[48] = (uint8_t)((faultStatus.TotalI2cErrors >> 16u) & 0xFFu);
    d[49] = (uint8_t)((faultStatus.TotalI2cErrors >> 24u) & 0xFFu);

    d[50] = (uint8_t)(faultStatus.TotalCrcErrors & 0xFFu);
    d[51] = (uint8_t)((faultStatus.TotalCrcErrors >> 8u) & 0xFFu);
    d[52] = (uint8_t)((faultStatus.TotalCrcErrors >> 16u) & 0xFFu);
    d[53] = (uint8_t)((faultStatus.TotalCrcErrors >> 24u) & 0xFFu);

    //0-RUN,1-正在进入轻睡,2-LIGHT_SLEEP,3-正在唤醒
    d[54] = (uint8_t)BMS_PowerGetState();
    

    /* XOR checksum over all data bytes */
    for (i = 0; i < BMS_DATA_LEN; i++)
    {
        chk ^= d[i];
    }

    /* assemble frame header and tail */
    frame[0]  = BMS_FRAME_HEADER1;
    frame[1]  = BMS_FRAME_HEADER2;
    frame[2]  = BMS_FRAME_CMD;
    frame[3]  = BMS_DATA_LEN;
    frame[4u + BMS_DATA_LEN] = chk;
    frame[5u + BMS_DATA_LEN] = BMS_FRAME_END1;
    frame[6u + BMS_DATA_LEN] = BMS_FRAME_END2;

    HAL_UART_Transmit(&huart1, frame, BMS_FRAME_LEN, 100);
}
