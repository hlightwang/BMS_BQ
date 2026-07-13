#ifndef __TRANS_NTC_OCV_H__
#define __TRANS_NTC_OCV_H__

#include <stdint.h>

int16_t Com_BQ769_TempChange(uint16_t uiADCV);
float   Com_BQ769_VolToSoc(uint16_t fVol);

#endif /* __TRANS_NTC_OCV_H__ */
