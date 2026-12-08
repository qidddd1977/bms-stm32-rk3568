#ifndef __BMS_ProtectTask_H
#define __BMS_ProtectTask_H

#include "main.h"

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"

#define Monitor_Protect_TimeSlice 250

typedef enum
{
    BMS_Standby = 0,
    BMS_Charge = 1,
    BMS_DisCharge = 2,
    BMS_Fault = 3,
    BMS_Recovery = 4,
    BMS_Sleep = 5,
    BMS_Enabled = 6,	
} BMS_Status;

/* 只读取当前状态，不触发任何保护/MOS 控制。 */
BMS_Status BMS_GetCurrentState(void);
void BMS_SetEnabledState(uint8_t fet_mask);
void Bms_ProtectTask(void *pvParameters );
void Bms_SafetyCheckTask(void *pvParameters);

extern EventGroupHandle_t system_eventgroup;
extern UART_HandleTypeDef huart1;

void BMS_Standby_Task(void);
void BMS_Charge_Task(void);
void BMS_DisCharge_Task(void);
void BMS_Fault_Task(void);
void BMS_Recovery_Task(void);
void BMS_Sleep_Task(void);


#endif
