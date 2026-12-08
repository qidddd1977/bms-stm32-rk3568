#ifndef __BMS_AnalysisTask_H
#define __BMS_AnalysisTask_H

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"

void Bms_AnalysisTask(void *pvParameters);
void Bms_AnalysisUpdata(void);	

extern EventGroupHandle_t data_ready_event;

#endif
