#ifndef __BMS_Protect_H
#define __BMS_Protect_H

#include <stdint.h>

#include "FreeRTOS.h"
#include "timers.h"

typedef enum
{
    BMS_FAULT_NONE        = 0,

    BMS_FAULT_CELL_OV     = (1U << 0),
    BMS_FAULT_CELL_UV     = (1U << 1),

    BMS_FAULT_DISCHG_OC   = (1U << 2),
    BMS_FAULT_SHORT       = (1U << 3),
    BMS_FAULT_CHG_OC      = (1U << 4),

    BMS_FAULT_CHG_OT      = (1U << 5),
    BMS_FAULT_CHG_UT      = (1U << 6),
    BMS_FAULT_DISCHG_OT   = (1U << 7),
    BMS_FAULT_DISCHG_UT   = (1U << 8),

    BMS_FAULT_NTC         = (1U << 9),
    BMS_FAULT_I2C         = (1U << 10),
    BMS_FAULT_AFE         = (1U << 11),
    BMS_FAULT_SENSOR      = (1U << 12)

} BMS_Fault_t;

typedef enum
{
    BMS_SoftCheck_NONE        = 0,

    BMS_SoftCheck_CELL_OV     = (1U << 0),
    BMS_SoftCheck_CELL_UV     = (1U << 1),

    BMS_SoftCheck_DISCHG_OC   = (1U << 2),
    BMS_SoftCheck_SHORT       = (1U << 3),
    BMS_SoftCheck_CHG_OC      = (1U << 4),

    BMS_SoftCheck_CHG_OT      = (1U << 5),
    BMS_SoftCheck_CHG_UT      = (1U << 6),
    BMS_SoftCheck_DISCHG_OT   = (1U << 7),
    BMS_SoftCheck_DISCHG_UT   = (1U << 8),

} BMS_SoftCheck_t;

int8_t Bms_HalProtectStandby(void);	
int8_t Bms_HalProtectCharge(void);			
int8_t Bms_HalProtectDisCharge(void);	
int8_t Bms_HalProtectFault(void);
int8_t Bms_HalProtectRecovery(void);	
int8_t Bms_HalProtectSleep(void);	


BMS_SoftCheck_t BMS_HalStandbySafetyCheck(void);
BMS_SoftCheck_t BMS_HalChargeSafetyCheck(void);				
BMS_SoftCheck_t BMS_HalDisChargeSafetyCheck(void);				
BMS_SoftCheck_t BMS_HalFaultSafetyCheck(void);				
BMS_SoftCheck_t BMS_HalRecoverySafetyCheck(void);				
BMS_SoftCheck_t BMS_HalSleepSafetyCheck(void);	
					
extern TimerHandle_t fault_timer;
#endif
