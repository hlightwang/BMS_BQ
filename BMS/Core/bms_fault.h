#ifndef __BMS_FAULT_H
#define __BMS_FAULT_H

#include <stdbool.h>
#include <stdint.h>

#include "bms_config.h"
#include "dri_soft_i2c_bq769x0.h"



typedef uint32_t BMS_FaultBitmapTypedef;    //使用一个32位整数保存多个故障

#define BMS_FAULT_NONE               0x00000000UL

/* AFE faults mapped from BQ76920 SYS_STAT. */
#define BMS_FAULT_AFE_OCD            (1UL << 0)     //放电过流
#define BMS_FAULT_AFE_SCD            (1UL << 1)     //放电短路
#define BMS_FAULT_AFE_OV             (1UL << 2)     //过压
#define BMS_FAULT_AFE_UV             (1UL << 3)     //欠压
#define BMS_FAULT_AFE_OVRD_ALERT     (1UL << 4)     //ALERT引脚外部异常
#define BMS_FAULT_DEVICE_XREADY      (1UL << 5)     //BQ内部设备故障

/* Communication faults. */
#define BMS_FAULT_COMM_I2C           (1UL << 8)     //BQ内部设备故障
#define BMS_FAULT_COMM_CRC           (1UL << 9)     //读取到了数据，但CRC校验错误

/* Control and initialization faults. */
#define BMS_FAULT_CONTROL_VERIFY     (1UL << 10)    //写入控制寄存器后，读回值与期望不一致
/* 例如希望关闭DSG：
 *  期望SYS_CTRL2.DSG_ON = 0
 *  实际读回DSG_ON = 1
 */
#define BMS_FAULT_CHG_UNKNOWN        (1UL << 11)    //无法确定充电MOS现在是开还是关
#define BMS_FAULT_DSG_UNKNOWN        (1UL << 12)    //无法确定放电MOS现在是开还是关
#define BMS_FAULT_INIT               (1UL << 13)    //BQ初始化、保护参数校验或者初始MOS关闭确认失败
#define BMS_FAULT_BALANCE_CONTROL    (1UL << 14)    //关闭或开启均衡寄存器失败，或者CELLBAL1读回不一致

/* 故障组合掩码 */
/* 这些掩码用于批量判断或者清除同类故障。
 * 例如：
 * if((faults & BMS_FAULT_COMM_MASK) != 0u)
 * {
 *     存在I2C或CRC通信故障 
 * }
 * 除当前AFE故障：
 * ActiveFaults &= ~BMS_FAULT_AFE_MASK;
 * 注意这只是清除软件位图中的AFE部分，随后会根据最新SYS_STAT重新填写。
 */
#define BMS_FAULT_AFE_MASK           \
    (BMS_FAULT_AFE_OCD |             \
     BMS_FAULT_AFE_SCD |             \
     BMS_FAULT_AFE_OV |              \
     BMS_FAULT_AFE_UV |              \
     BMS_FAULT_AFE_OVRD_ALERT |      \
     BMS_FAULT_DEVICE_XREADY)

#define BMS_FAULT_COMM_MASK          \
    (BMS_FAULT_COMM_I2C |            \
     BMS_FAULT_COMM_CRC)

#define BMS_FAULT_UNKNOWN_MASK       \
    (BMS_FAULT_CHG_UNKNOWN |         \
     BMS_FAULT_DSG_UNKNOWN)

#define BMS_FAULT_CONTROL_MASK       \
    (BMS_FAULT_CONTROL_VERIFY |      \
     BMS_FAULT_UNKNOWN_MASK |        \
     BMS_FAULT_BALANCE_CONTROL)

/* 故障等级用于显示、上报或者后续决定系统模式 */
typedef enum
{
    BMS_FAULT_LEVEL_NONE = 0,   // 无故障
    BMS_FAULT_LEVEL_WARNING,    // 警告，不一定立即切断
    BMS_FAULT_LEVEL_PROTECTION, // 电池保护故障
    BMS_FAULT_LEVEL_CRITICAL    // 状态不确定或设备级严重故障
} BMS_FaultLevelTypedef;

/* 软件对硬件MOS真实状态的判断 */
typedef enum
{
    BMS_MOS_STATE_OFF = 0,      // 已经从SYS_CTRL2确认目标位为0
    BMS_MOS_STATE_ON,           // 已经从SYS_CTRL2确认目标位为1
    BMS_MOS_STATE_UNKNOWN       // 无法通过通信确认,硬件可能开，也可能关软件没有可靠证据
} BMS_MosStateTypedef;

/* 统一控制接口要操作哪个MOS */
typedef enum
{
    BMS_MOS_CHANNEL_CHARGE = 0,
    BMS_MOS_CHANNEL_DISCHARGE
} BMS_MosChannelTypedef;

typedef enum
{
    BMS_FAULT_CMD_OK = 0,       // 控制成功并读回确认
    BMS_FAULT_CMD_DENIED,       // 当前故障或模式不允许开启
    BMS_FAULT_CMD_HW_ERROR,     // BQ通信或控制失败
    BMS_FAULT_CMD_NOT_READY,    // Fault/BQ尚未初始化完成
    BMS_FAULT_CMD_INVALID_ARG   // 通道或状态参数非法
} BMS_FaultCommandResultTypedef;
/* DENIED：系统主动拒绝，没有执行开启
 * HW_ERROR：尝试执行了，但硬件控制或确认失败
 */

typedef struct
{
    BMS_FaultBitmapTypedef ActiveFaults;    // 当前仍在生效的故障
    BMS_FaultBitmapTypedef LatchedFaults;   // 历史锁存故障.即使已经恢复，仍保留记录，直到上层主动清除。
    BMS_FaultLevelTypedef FaultLevel;       // 当前活动故障的最高等级

    BMS_MosStateTypedef ChargeMosState;     // CHG和DSG的真实三态
    BMS_MosStateTypedef DischargeMosState;

    bool ChargeAllowed;             // 是否允许开启CHG
    bool DischargeAllowed;          // 是否允许开启DSG
    bool BalanceAllowed;            // 是否允许开启均衡
    bool AfeReady;                  // BQ是否已经初始化并通过保护配置及初始MOS关闭校验

    uint8_t LastSysStat;                    // 最近一次成功读取的BQ76920 SYS_STAT 原始值
    BQ769X0_ResultTypedef LastCommResult;   // 最近一次关键通信结果

    uint16_t CommFailCount;         // 连续通信失败次数,一旦有一次完整通信成功，该计数归零。
    uint16_t CommRecoverCount;      // 通信故障后连续成功次数
    uint32_t TotalI2cErrors;        // 系统启动以来累计I?C错误数
    uint32_t TotalCrcErrors;        // 系统启动以来累计CRC错误数
} BMS_FaultStatusTypedef;

void BMS_FaultInit(void);

void BMS_FaultSetAfeReady(BQ769X0_ResultTypedef initResult);

void BMS_FaultTaskEntry(void *pvParameters);

BMS_FaultCommandResultTypedef BMS_FaultRequestMos(BMS_MosChannelTypedef channel,BMS_StateTypedef state);

void BMS_FaultRequestClear(BMS_FaultBitmapTypedef faultMask);

void BMS_FaultGetStatus(BMS_FaultStatusTypedef *status);

void BMS_FaultReportBalanceFailure(BQ769X0_ResultTypedef result);

bool BMS_FaultIsChargeAllowed(void);
bool BMS_FaultIsDischargeAllowed(void);
bool BMS_FaultIsBalanceAllowed(void);

#endif
