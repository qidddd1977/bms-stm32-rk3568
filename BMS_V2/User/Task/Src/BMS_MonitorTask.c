#include "BMS_MonitorTask.h"
#include "BMS_APP.h"
#include "BMS_Communication.h"
#include "BMS_Monitor.h"
#include "drv_soft_bq76920.h"
#include "main.h"

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"
#include <stdio.h>
#include <string.h>

void Bms_MonitorUpdata(void)
{
    Bms_HalMonitorCellVoltage();

    // Monitor Batttery Voltage
    Bms_HalMonitorBattteryVoltage();

    // Monitor Batttery Current
    Bms_HalMonitorCellCurrent();

    // Monitor Cell Tempturate
    Bms_HalMonitorCellTempturate();
}

void Bms_MonitorTask(void *pvParameters)
{

    while (1)
    {

        Bms_MonitorUpdata();
        BMS_CanPublishMonitor(&Bms_MonitorData, BQ76920_MonitorValidMask);

        xEventGroupSetBits(data_ready_event, (1U << 0));

        vTaskDelay(pdMS_TO_TICKS(Monitor_Task_TimeSlice));
    }
}

void Bms_AlertTask(void *pvParameters)
{
    uint8_t sys_stat;

    xEventGroupSetBits(interrupt_event, (1U << 0));

    while (1)
    {
        EventBits_t bit =
            xEventGroupWaitBits(interrupt_event, 0x3F, pdTRUE, pdFALSE, portMAX_DELAY);

        sys_stat = BMS_Read_System_Status();

        if (sys_stat & 0x80U)
        {
            BMS_Write_System_Status(0x80);
        }

        if (sys_stat & 0x3FU)
        {
            xEventGroupSetBitsFromISR(system_eventgroup, (EventBits_t)(0x01 << 3), NULL);
        }
    }
}
