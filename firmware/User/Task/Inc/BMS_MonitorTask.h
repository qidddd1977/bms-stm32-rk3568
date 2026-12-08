#ifndef __BMS_MonitorTask_H
#define __BMS_MonitorTask_H

#include "main.h"

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"

#define Monitor_Task_TimeSlice 250



void Bms_MonitorTask(void *pvParameters );
void Bms_AlertTask(void *pvParameters );
	
extern UART_HandleTypeDef huart1;
extern EventGroupHandle_t interrupt_event;
extern EventGroupHandle_t system_eventgroup;
extern EventGroupHandle_t data_ready_event;

#endif
