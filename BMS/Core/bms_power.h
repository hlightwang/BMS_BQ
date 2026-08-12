#ifndef __BMS_POWER_H__
#define __BMS_POWER_H__

#include "stdbool.h"
#include "stdint.h"



typedef enum
{
    BMS_POWER_RUN = 0,                 /* 正常运行：各任务使用正常周期，Idle Hook不执行轻睡WFI */
    BMS_POWER_ENTERING_LIGHT_SLEEP,    /* 正在进入轻睡：执行进入条件检查和停止均衡 */
    BMS_POWER_LIGHT_SLEEP,             /* 轻睡保持：任务降频，FreeRTOS空闲时执行普通Sleep WFI */
    BMS_POWER_WAKING                   /* 正在退出轻睡：过渡状态，随后恢复到RUN */
} BMS_PowerStateTypedef;

/*
 * 轻睡控制接口的执行结果。
 * 注意：该枚举描述“本次请求”的执行结果，不是系统当前电源状态。
 */
typedef enum
{
    BMS_POWER_RESULT_OK = 0,           /* 请求执行成功，目标状态已经生效 */
    BMS_POWER_RESULT_ALREADY,          /* 请求前已经处于目标状态，无需重复执行 */
    BMS_POWER_RESULT_BUSY,             /* 当前处于过渡状态，暂时不能接受本次请求 */
    BMS_POWER_RESULT_AFE_NOT_READY,    /* BQ76920/AFE尚未初始化完成，拒绝进入轻睡 */
    BMS_POWER_RESULT_COMM_ERROR,       /* 最近一次与BQ76920通信失败，状态不可信 */
    BMS_POWER_RESULT_MOS_NOT_OFF,      /* 充电MOS或放电MOS没有确认关闭 */
    BMS_POWER_RESULT_BALANCE_ERROR     /* 进入前停止并校验均衡失败 */
} BMS_PowerResultTypedef;

/* 获取当前电源状态，供Monitor、Analysis、Info和上位机状态上传使用。 */
BMS_PowerStateTypedef BMS_PowerGetState(void);

/* 当前是否已经真正进入轻睡；进入中和唤醒中均返回false。 */
bool BMS_PowerIsLightSleep(void);

/* 请求进入轻睡。只负责状态检查和停止均衡，不进入STOP/SHIP模式。 */
BMS_PowerResultTypedef BMS_PowerEnterLightSleep(void);

/* 请求退出轻睡。只恢复任务正常周期，不自动恢复MOS和均衡。 */
BMS_PowerResultTypedef BMS_PowerExitLightSleep(void);

/* ===== FreeRTOS Tickless 睡眠回调（由FreeRTOSConfig.h里的宏自动调用）===== */
/* 进入Tickless睡眠前：只允许普通Sleep，并记录SysTick计数起点 */
void BMS_PowerPreSleepProcessing(uint32_t xExpectedIdleTime);
/* 退出Tickless睡眠后：把睡眠期间SysTick少走的计数补偿进HAL的uwTick */
void BMS_PowerPostSleepProcessing(uint32_t xExpectedIdleTime);


#endif
