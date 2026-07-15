/*
 * ═══════════════════════════════════════════════════════════
 * NOTE: This file was recovered from BMS_V4.1 project logs.
 * The V5.0 version was truncated (only 32 lines recovered).
 * V4.1 and V5.0 share the same I2C driver architecture
 * (STM32F1 + BQ769x0 + software I2C + CRC8).
 * The V4.1 version (284 lines, 9.6KB) is the most complete
 * version available. Minor API differences may exist between
 * V4.1 and V5.0 - review before use.
 * ═══════════════════════════════════════════════════════════
 */
#include "dri_soft_i2c.h"

/* 延时函数，用于控制软件I2C时序 */
static void I2C_Delay(void)
{
    uint16_t i = 50;
    while(i--) __NOP();
}

/* I2C引脚初始化 */
void I2C_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    
    /* 使能GPIO端口时钟 */
    SOFT_I2C_GPIO_CLK_ENABLE();
    
    /* 配置SCL与SDA引脚为开漏输出模式 */
    GPIO_InitStruct.Pin = SOFT_I2C_SCL_PIN | SOFT_I2C_SDA_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(SOFT_I2C_GPIO_PORT, &GPIO_InitStruct);
    
    /* 空闲状态将SCL、SDA拉高 */
    I2C_SCL_H();
    I2C_SDA_H();
}

/* I2C起始信号 */
void I2C_Start(void)
{
    I2C_SDA_H();
    I2C_SCL_H();
    I2C_Delay();
    I2C_SDA_L();
    I2C_Delay();
    I2C_SCL_L();
}

/* I2C停止信号 */
void I2C_Stop(void)
{
    I2C_SDA_L();
    I2C_SCL_L();
    I2C_Delay();
    I2C_SCL_H();
    I2C_Delay();
    I2C_SDA_H();
    I2C_Delay();
}

/* 等待从机应答信号 */
uint8_t I2C_WaitAck(void)
{
    uint16_t timeout = 1000;
    
    I2C_SDA_H();
    I2C_Delay();
    I2C_SCL_H();
    I2C_Delay();
    
    while(I2C_SDA_READ())
    {
        if(--timeout == 0)
        {
            I2C_SCL_L();
            return 1;  // 无应答，超时失败
        }
    }
    
    I2C_SCL_L();
    I2C_Delay();
    return 0;  // 成功收到应答
}

/* 主机发送应答信号 */
void I2C_SendAck(void)
{
    I2C_SDA_L();
    I2C_Delay();
    I2C_SCL_H();
    I2C_Delay();
    I2C_SCL_L();
    I2C_Delay();
}

/* 主机发送非应答信号 */
void I2C_SendNoAck(void)
{
    I2C_SDA_H();
    I2C_Delay();
    I2C_SCL_H();
    I2C_Delay();
    I2C_SCL_L();
    I2C_Delay();
}

/* I2C发送一个字节数据 */
void I2C_SendByte(uint8_t byte)
{
    uint8_t i;
    for(i = 0; i < 8; i++)
    {
        if(byte & 0x80)
            I2C_SDA_H();
        else
            I2C_SDA_L();
        
        I2C_Delay();
        I2C_SCL_H();
        I2C_Delay();
        I2C_SCL_L();
        
        byte <<= 1;
    }
    I2C_SDA_H();
}

/* I2C读取一个字节数据 */
uint8_t I2C_ReceiveByte(void)
{
    uint8_t i, byte = 0;
    
    I2C_SDA_H();
    for(i = 0; i < 8; i++)
    {
        I2C_SCL_H();
        I2C_Delay();
        byte <<= 1;
        if(I2C_SDA_READ())
            byte |= 0x01;
        I2C_SCL_L();
        I2C_Delay();
    }
    
    return byte;
}

/* 向BQ769x0批量写入数据：设备地址、寄存器地址、数据缓冲区、数据长度 */
uint8_t I2C_WriteBytes(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint16_t len)
{
    uint16_t i;
    
    I2C_Start();
    
    /* 发送设备地址 + 写方向位 */
    I2C_SendByte(devAddr);
    if(I2C_WaitAck())
    {
        I2C_Stop();
        return 1;
    }
    
    /* 发送目标寄存器地址 */
    I2C_SendByte(regAddr);
    if(I2C_WaitAck())
    {
        I2C_Stop();
        return 1;
    }
    
    /* 循环写入所有数据 */
    for(i = 0; i < len; i++)
    {
        I2C_SendByte(data[i]);
        if(I2C_WaitAck())
        {
            I2C_Stop();
            return 1;
        }
    }
    
    I2C_Stop();
    return 0;
}

/* 从BQ769x0批量读取寄存器数据 */
uint8_t I2C_ReadBytes(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint16_t len)
{
    uint16_t i;
    
    /* 先写寄存器地址（寻址阶段） */
    I2C_Start();
    I2C_SendByte(devAddr & 0xFE);  // 写模式
    if(I2C_WaitAck())
    {
        I2C_Stop();
        return 1;
    }
    
    I2C_SendByte(regAddr);
    if(I2C_WaitAck())
    {
        I2C_Stop();
        return 1;
    }
    
    /* 重启起始信号，切换为读模式 */
    I2C_Start();
    I2C_SendByte(devAddr | 0x01);  // 读模式
    if(I2C_WaitAck())
    {
        I2C_Stop();
        return 1;
    }
    
    for(i = 0; i < len; i++)
    {
        data[i] = I2C_ReceiveByte();
        if(i == len - 1)
            I2C_SendNoAck();  // 最后一个字节发送非应答，通知从机结束传输
        else
            I2C_SendAck();    // 非末尾字节发送应答，继续读取
    }
    
    I2C_Stop();
    return 0;
}

/* 写入单个字节封装函数 */
uint8_t I2C_WriteOneByte(uint8_t devAddr, uint8_t regAddr, uint8_t data)
{
    return I2C_WriteBytes(devAddr, regAddr, &data, 1);
}

/* 读取单个字节封装函数 */
uint8_t I2C_ReadOneByte(uint8_t devAddr, uint8_t regAddr, uint8_t *data)
{
    return I2C_ReadBytes(devAddr, regAddr, data, 1);
}
