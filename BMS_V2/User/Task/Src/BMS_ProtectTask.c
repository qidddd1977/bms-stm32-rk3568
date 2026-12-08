#include "BMS_ProtectTask.h"
#include "BMS_Balance.h"
#include "BMS_Communication.h"
#include "BMS_Control.h"
#include "BMS_Protect.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"

#include "main.h"

extern BMS_Fault_t bms_fault_status;
extern BMS_SoftCheck_t bms_softcheck_status;

static volatile BMS_Status BMS_SystemStatus = BMS_Standby;

void Bms_ProtectTask(void *pvParameters)
{
    (void)pvParameters;
    while (1)
    {
        EventBits_t bits =
            xEventGroupWaitBits(system_eventgroup, 0x7FU, pdTRUE, pdFALSE, pdMS_TO_TICKS(250));
        /* 故障优先，不允许同轮控制请求盖过保护事件。 */
        if ((bits & (1U << 3)) != 0U)
        {
            BMS_Fault_Task();
        }
        else if ((bits & 1U) != 0U)
        {
            BMS_Standby_Task();
        }
        else if ((bits & (1U << 1)) != 0U)
        {
            BMS_Charge_Task();
        }
        else if ((bits & (1U << 2)) != 0U)
        {
            BMS_DisCharge_Task();
        }
        else if ((bits & (1U << 5)) != 0U)
        {
            BMS_Sleep_Task();
        }
        if ((bits & (1U << 6)) != 0U)
        {
            BMS_ControlProcessPending();
        }
        if ((bits & (1U << 4)) != 0U && BMS_ControlAutomaticEnabled() &&
            BMS_GetCurrentState() == BMS_Fault)
        {
            BMS_Recovery_Task();
        }
        BMS_BalanceService();
        g_bms_can_diagnostics.protection_stack_free = uxTaskGetStackHighWaterMark(NULL);
    }
}

void Bms_SafetyCheckTask(void *pvParameters)
{
    while (1)
    {
        if (BMS_SystemStatus == BMS_Standby || BMS_SystemStatus == BMS_Enabled)
        {
            if (BMS_HalStandbySafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        else if (BMS_SystemStatus == BMS_Charge)
        {
            if (BMS_HalChargeSafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        else if (BMS_SystemStatus == BMS_DisCharge)
        {
            if (BMS_HalDisChargeSafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        else if (BMS_SystemStatus == BMS_Fault)
        {
            if (BMS_HalFaultSafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        else if (BMS_SystemStatus == BMS_Recovery)
        {
            if (BMS_HalRecoverySafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        else if (BMS_SystemStatus == BMS_Sleep)
        {
            if (BMS_HalSleepSafetyCheck() != 0)
            {
                xEventGroupSetBits(system_eventgroup, (EventBits_t)(0x01 << 3));
            }
        }
        g_bms_can_diagnostics.safety_stack_free = uxTaskGetStackHighWaterMark(NULL);
        vTaskDelay(pdMS_TO_TICKS(Monitor_Protect_TimeSlice));
    }
}

void BMS_Standby_Task()
{

    Bms_HalProtectStandby();

    BMS_SystemStatus = BMS_Standby;

    Printf("System Enter BMS_Standby Mode\r\n ");
}

void BMS_Charge_Task()
{

    if (Bms_HalProtectCharge() == -1)
    {
        return;
    }

    BMS_SystemStatus = BMS_Charge;

    Printf("System Enter BMS_Charge Mode\r\n ");
}

void BMS_DisCharge_Task()
{

    if (Bms_HalProtectDisCharge() == -1)
    {
        return;
    }

    BMS_SystemStatus = BMS_DisCharge;

    Printf("System Enter BMS_DisCharge Mode\r\n ");
}

void BMS_Fault_Task()
{

    BMS_SystemStatus = BMS_Fault;

    Printf("System Enter BMS_Fault Mode\r\n ");

    Bms_HalProtectFault();
}

void BMS_Recovery_Task(void)
{
    (void)BMS_ControlRecover();
}

/* 此状态描述通路使能，不把 MOS 开启误认为已经有充放电电流。 */
void BMS_SetEnabledState(uint8_t fet_mask)
{
    if (BMS_SystemStatus == BMS_Fault && (bms_fault_status != 0 || bms_softcheck_status != 0))
    {
        return;
    }
    BMS_SystemStatus = fet_mask == 3U   ? BMS_Enabled
                       : fet_mask == 1U ? BMS_Charge
                       : fet_mask == 2U ? BMS_DisCharge
                                        : BMS_Standby;
}

void BMS_Sleep_Task()
{
    Bms_HalProtectSleep();

    if (BMS_SystemStatus == BMS_Fault)
    {
        return;
    }

    BMS_SystemStatus = BMS_Sleep;

    Printf("System Enter BMS_Sleep Mode\r\n ");
}

/* CAN 上报使用的只读状态接口，保留原任务状态机。 */
BMS_Status BMS_GetCurrentState(void)
{
    return BMS_SystemStatus;
}
