#ifndef __BMS_CommunicationTask_H
#define __BMS_CommunicationTask_H

#include "main.h"

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"

#define Monitor_Task_TimeSlice 250

void Bms_SendTask(void *pvParameters );
void Bms_ReceiveTask(void *pvParameters );
void Bms_CanReceiveTask(void *pvParameters );
#endif
