#include "BMS_CommunicationTask.h"
#include "BMS_APP.h"
#include "BMS_Communication.h"
#include "BMS_Monitor.h"

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"
#include "queue.h"
#include <stdio.h>
#include <string.h>

#include "bsp_can.h"

extern QueueHandle_t xQueueForUsart1GataKeeper;
extern int fault_flag;
extern CAN_HandleTypeDef hcan;
extern volatile HAL_StatusTypeDef g_can_init_status;

volatile uint32_t can_before_receive = 0;
volatile uint32_t can_after_receive = 0;
volatile BaseType_t can_receive_result = -1;

/* 保留原有串口状态输出，降低到每十个遥测周期一次。 */
static void log_monitor_data(void)
{
    uint16_t fault;

    if (fault_flag)
    {
        fault = BMS_Read_Fault_Status();

        Printf("fault is %hu\r\n", fault);

        fault_flag = 0;
    }

    Printf("/*********************************/ \r\n "
           " Cell 1      Voltage  is %.3f V\r\n "
           " Cell 2      Voltage  is %.3f V\r\n "
           " Cell 3      Voltage  is %.3f V\r\n "
           " Cell 4      Voltage  is %.3f V\r\n "
           " Cell 5      Voltage  is %.3f V\r\n "
           " Batttery    Voltage  is %.3f V\r\n "
           " Cell        Current  is %.3f A\r\n "
           " Cell      Tempturate is %.3f C\r\n "
           "/*********************************/ \r\n ",
           Bms_MonitorData.CellVoltage[0], Bms_MonitorData.CellVoltage[1],
           Bms_MonitorData.CellVoltage[2], Bms_MonitorData.CellVoltage[3],
           Bms_MonitorData.CellVoltage[4], Bms_MonitorData.BatteryVoltage,
           Bms_MonitorData.CellCurrent, Bms_MonitorData.CellTempturate);
}

void Bms_SendTask(void *pvParameters)
{
    uint32_t log_cycle = 0;
	
    const TickType_t period = pdMS_TO_TICKS(Monitor_Task_TimeSlice);
	
    g_can_init_status = BMS_CanInitialize(&hcan);
	
    while (1)
    {
        const TickType_t started = xTaskGetTickCount();
			
        TickType_t spent;
			
        if (g_can_init_status == HAL_OK)
        {
            BMS_CanSendTelemetry();
        }
				
        if ((log_cycle++ % 10U) == 0U)
        {
            log_monitor_data();
        }
				
        spent = (TickType_t)(xTaskGetTickCount() - started);
				
        /* 周期发送与立即上报共用同一任务，通知可提前唤醒，无需新增任务框架。 */
        (void)ulTaskNotifyTake(pdTRUE, spent < period ? period - spent : 1U);
    }
}

void Bms_ReceiveTask(void *pvParameters)
{
    char event;

    while (1)
    {
        xQueueReceive(xQueueForUsart1GataKeeper, &event, portMAX_DELAY);

        if (event == 1)
        {
            BMS_Write_System_Status(BMS_CLEAR_OV);
        }
        else if (event == 2)
        {
            BMS_Write_System_Status(BMS_CLEAR_UV);
        }
        else if (event == 3)
        {
            BMS_Write_System_Status(BMS_CLEAR_SCD);
        }
        else if (event == 4)
        {
            BMS_Write_System_Status(BMS_CLEAR_OCD);
        }

        Printf("Manual Reset\r\n");
    }
}

void Bms_CanReceiveTask(void *pvParameters)
{
    BSP_CAN_Frame_t frame;
	
	
    while (g_can_init_status != HAL_OK)
    {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
		
    while (1)
    {
        can_before_receive = HAL_GetTick();
			
        can_receive_result = BSP_CAN_Receive(&frame, portMAX_DELAY);
			
        can_after_receive = HAL_GetTick();
			
        if (can_receive_result == pdPASS)
        {
            BMS_CanProcessRequest(&frame);
        }
    }
}
