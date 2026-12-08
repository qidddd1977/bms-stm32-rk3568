#ifndef __BMS_APP_H
#define __BMS_APP_H

#include "main.h"

#define BMS_CLEAR_UV   0x08U  
#define BMS_CLEAR_OV   0x04U  
#define BMS_CLEAR_SCD  0x02U  
#define BMS_CLEAR_OCD  0x01U  


uint8_t BMS_Read_System_Status(void);
void BMS_Write_System_Status(uint8_t SYS_CTRL1_Para);
uint16_t BMS_Read_Fault_Status(void);
void BMS_Write_System_Status(uint8_t SYS_CTRL1_Para);


#endif
