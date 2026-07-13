#ifndef __DRI_SOFT_I2C_H
#define __DRI_SOFT_I2C_H

#include "stm32f1xx_hal.h"

/* 软件I2C引脚定义，可根据实际硬件修改 */
#define SOFT_I2C_SCL_PIN        GPIO_PIN_14
#define SOFT_I2C_SDA_PIN        GPIO_PIN_13
#define SOFT_I2C_GPIO_PORT      GPIOB
#define SOFT_I2C_GPIO_CLK_ENABLE()    __HAL_RCC_GPIOB_CLK_ENABLE()

/* I2C引脚电平操作宏定义 */
#define I2C_SCL_H()     HAL_GPIO_WritePin(SOFT_I2C_GPIO_PORT, SOFT_I2C_SCL_PIN, GPIO_PIN_SET)
#define I2C_SCL_L()     HAL_GPIO_WritePin(SOFT_I2C_GPIO_PORT, SOFT_I2C_SCL_PIN, GPIO_PIN_RESET)
#define I2C_SDA_H()     HAL_GPIO_WritePin(SOFT_I2C_GPIO_PORT, SOFT_I2C_SDA_PIN, GPIO_PIN_SET)
#define I2C_SDA_L()     HAL_GPIO_WritePin(SOFT_I2C_GPIO_PORT, SOFT_I2C_SDA_PIN, GPIO_PIN_RESET)
#define I2C_SDA_READ()  HAL_GPIO_ReadPin(SOFT_I2C_GPIO_PORT, SOFT_I2C_SDA_PIN)

/* 底层时序函数声明 */
void I2C_Init(void);
void I2C_Start(void);
void I2C_Stop(void);
uint8_t I2C_WaitAck(void);
void I2C_SendAck(void);
void I2C_SendNoAck(void);
void I2C_SendByte(uint8_t byte);
uint8_t I2C_ReceiveByte(void);

/* 适配BQ769x0的读写接口 */
uint8_t I2C_WriteBytes(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint16_t len);
uint8_t I2C_ReadBytes(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint16_t len);
uint8_t I2C_WriteOneByte(uint8_t devAddr, uint8_t regAddr, uint8_t data);
uint8_t I2C_ReadOneByte(uint8_t devAddr, uint8_t regAddr, uint8_t *data);

#endif
