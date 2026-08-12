#include "bms_hal_comm.h"

static uint8_t rx_byte;          // 串口接收单字节缓存
extern BMS_GlobalParamTypedef BMS_GlobalParam;

//1开启放电
//2关闭放电
//3开启充电
//4关闭充电
//5开启均衡
//6关闭均衡
//7请求清除SCD
//8请求清除OVRD_ALERT
//9清除已经恢复的历史故障
extern volatile BMS_UartCommandTypedef BMS_UartCommand; //串口接收标志位，1执行对应动作，执行后置0
/**
 * @brief  初始化BMS串口通信接收中断
 * @note   在 MX_USART1_UART_Init 初始化之后调用
 */
void BMS_HAL_COMM_Init(void)
{
    // 开启串口1接收中断，每次接收1个字节
    HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
}

/**
 * @brief  串口接收完成回调函数，HAL库自动调用
 * @param  huart: 串口句柄
 * @note   每收到1个字节触发一次，根据串口指令切换BMS系统模式
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)  // 判断是否为串口1
    {
        // 根据接收的指令字符切换BMS系统模式
        switch (rx_byte)
        {
            // case '1':
            //     BMS_GlobalParam.SysMode = BMS_MODE_CHARGE;     // 充电模式
            //     break;
            // case '2':
            //     BMS_GlobalParam.SysMode = BMS_MODE_DISCHARGE;  // 放电模式
            //     break;
            // case '3':
            //     BMS_GlobalParam.SysMode = BMS_MODE_STANDBY;    // 待机模式
            //     break;
            // default:
            //     break;  // 无效指令直接忽略
            case '1':
                BMS_UartCommand = BMS_UART_CMD_DSG_ON;
                break;
            case '2':
                BMS_UartCommand = BMS_UART_CMD_DSG_OFF;
                break;
            case '3':
                BMS_UartCommand = BMS_UART_CMD_CHG_ON;
                break;
            case '4':
                BMS_UartCommand = BMS_UART_CMD_CHG_OFF;
                break;
            case '5':
                BMS_UartCommand = BMS_UART_CMD_BALANCE_ON;
                break;
            case '6':
                BMS_UartCommand = BMS_UART_CMD_BALANCE_OFF;
                break;
            case '7':
                BMS_UartCommand = BMS_UART_CMD_CLEAR_SCD;
                break;
            case '8':
                BMS_UartCommand = BMS_UART_CMD_CLEAR_OVRD;
                break;
            case '9':
                BMS_UartCommand = BMS_UART_CMD_CLEAR_HISTORY;
                break;
            case 'S':
            case 's':
                BMS_UartCommand = BMS_UART_CMD_LIGHT_SLEEP;
                break;
            case 'W':
            case 'w':
                BMS_UartCommand = BMS_UART_CMD_WAKE;
                break;
            default:
                break;
        }

        // 重新开启下一次接收中断，持续监听，单次只接收一个字节
        HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
    }
}
