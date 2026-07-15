#ifndef __COMMON_DEBUG_H
#define __COMMON_DEBUG_H

#include "usart.h"
#include "stdio.h"

#define BMS_DBG_SECTION_NAME	BMS_DBG_TAG

//日志分级打印宏定�?

//#define DEBUG_ENABLE  // 注释此�?�关�?调试输出；取消注释则打开
#ifdef DEBUG_ENABLE
//通用printf调试打印
#define debug_printf(format,...) printf("[%s:%d]"format"\r\n", __FILE__,__LINE__,##__VA_ARGS__)

#define BMS_ERROR(fmt,arg...)                                   \
        do                                                      \
        {                                                       \
            printf("[BMS ERROR][%s]",BMS_DBG_SECTION_NAME);     \
            printf(fmt"\r\n", ##arg);                           \
        } while (0)

#define BMS_WARNING(fmt, arg...)                                 \
        do                                                      \
        {                                                       \
            printf("[BMS WARNING][%s]", BMS_DBG_SECTION_NAME);  \
            printf(fmt"\r\n", ##arg);                           \
        } while(0)        

#define BMS_INFO(fmt, arg...)                                    \
        do                                                      \
        {                                                       \
            printf("[BMS INFO][%s]", BMS_DBG_SECTION_NAME);     \
            printf(fmt"\r\n", ##arg);                           \
        } while(0)
#else
#define debug_printf(format,...)
#define BMS_ERROR(fmt,arg...)
#define BMS_WARNING(fmt,arg...)
#define BMS_INFO(fmt,arg...)
#endif
#endif

      
