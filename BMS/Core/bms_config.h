#ifndef BMS_CONFIG_H
#define BMS_CONFIG_H

// BQ chip I2C address
#define BQ769x0_ADDR_WRITE      0x10
#define BQ769x0_ADDR_READ       0x11

// Cell protection thresholds (V)
#define TLB_OV_PROTECT          4.25
#define TLB_OV_RELIEVE          4.10
#define TLB_UV_PROTECT          2.80
#define TLB_UV_RELIEVE          3.00
#define TLB_SHUTDOWN_VOLTAGE    2.80
#define TLB_BALANCE_VOLTAGE     3.30

// BQ chip wakeup pin
#define BQ_WakeUp_Pin           GPIO_PIN_15
#define BQ_WakeUp_GPIO_Port     GPIOA

// Cell count and temperature sensor count
#define BQ_CELL_NUM             5
#define BQ_TEM_NUM              1

// Battery capacity
#define BMS_BATTERY_CAPACITY    2.2
#define BMS_BATTERY_CAPACITY_MA 2200

// SOC thresholds
#define SOC_STOP_CHG_VALUE      1
#define SOC_START_CHG_VALUE     0.99
#define SOC_STOP_DSG_VALUE      0
#define SOC_START_DSG_VALUE     0.01

// Balance configuration
#define BALANCE_DIFFE_VOLTAGE   0.05
#define BALANCE_CYCLE_TIME      30
#define BALANCE_VOLT_RISE_DELAY 5000

typedef enum
{
    BMS_STATE_ENABLE,
    BMS_STATE_DISABLE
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
