#ifndef BMS_CONFIG_H
#define BMS_CONFIG_H

// BQ芯片I2C通讯地址
#define BQ769x0_ADDR_WRITE      0x10
#define BQ769x0_ADDR_READ       0x11


// BQ芯片唤醒引脚
#define BQ_WakeUp_Pin           GPIO_PIN_15
#define BQ_WakeUp_GPIO_Port     GPIOA

// 电芯数量、温度传感器数量
#define BQ_CELL_NUM             5
#define BQ_TEM_NUM              1

// 电池容量
#define BMS_BATTERY_CAPACITY    2.2f
#define BMS_BATTERY_CAPACITY_MA 2200

// SOC动作阈值
#define SOC_STOP_CHG_VALUE      1.00f
#define SOC_START_CHG_VALUE     0.99f
#define SOC_STOP_DSG_VALUE      0.00f
#define SOC_START_DSG_VALUE     0.01f

// 均衡相关配置
#define BALANCE_DIFFE_VOLTAGE   0.05f    // 电芯压差开启均衡阈值(V)
#define BALANCE_CYCLE_TIME      30u      // 均衡周期(s)
#define BALANCE_VOLT_RISE_DELAY 5000u    // 电压回升防抖延时(ms)

//7.23: 添加电流电压保护配置
/* AFE 硬件保护参数 */
#define BMS_OCD_THRESHOLD            0x00u /* 过流保护阈值 8mV / 5mΩ = 1.6A */
#define BMS_OCD_DELAY               0x03u /* 过流保护延时 80ms */

#define BMS_SCD_THRESHOLD            0x00u /* 短路保护阈值 22mV / 5mΩ = 4.4A */
#define BMS_SCD_DELAY               0x03u /* 短路保护延时 400us */
#define BMS_RSNS                    0x00u /* 低阈值模式 */

/* BMS 软件过流保护 */
#define BMS_DSG_OC_LIMIT_A          0.30f /* 放电过流保护阈值(A) */
#define BMS_DSG_OC_DELAY_MS         500u  /* 放电过流保护延时(ms) */

#define BMS_CHG_OC_LIMIT_A          2.20f /* 充电过流保护阈值(A) */
#define BMS_CHG_OC_DELAY_MS         1000u /* 充电过流保护延时(ms) */

/* 故障解除阈值 */
#define BMS_OV_RELEASE_V            4.10f /* 过压恢复阈值(V) */
#define BMS_UV_RELEASE_V            3.00f /* 欠压恢复阈值(V) */
#define BMS_FAULT_RELEASE_DELAY_MS  5000u /* 故障恢复防抖延时(ms) */
#define TLB_OV_PROTECT          4.25f    // 单体过压保护阈值
#define TLB_UV_PROTECT          2.80f    // 单体欠压保护阈值
#define TLB_BALANCE_VOLTAGE     3.30f    // 开启均衡电压阈值

/* I2C通讯故障配置 */
#define BMS_COMM_FAIL_LIMIT         3u    /* 通讯错误计数阈值 */
#define BMS_COMM_RECOVER_LIMIT      5u    /* 通讯恢复正常计数阈值 */
#define BMS_FAULT_POLL_PERIOD_MS    100u  /* 故障轮询周期(ms) */

typedef enum
{
    BMS_STATE_DISABLE = 0,
    BMS_STATE_ENABLE = 1
} BMS_StateTypedef;

typedef enum
{
    BMS_MODE_NULL,
    BMS_MODE_CHARGE,
    BMS_MODE_DISCHARGE,
    BMS_MODE_STANDBY,
    BMS_MODE_SLEEP,
} BMS_SysModeTypedef;

typedef struct
{
    BMS_SysModeTypedef SysMode;
    BMS_StateTypedef Charge;
    BMS_StateTypedef Discharge;
    BMS_StateTypedef Balance;
} BMS_GlobalParamTypedef;

#endif

