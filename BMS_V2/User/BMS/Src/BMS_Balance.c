#include "BMS_Balance.h"
#include "BMS_Communication.h"
#include "BMS_Protect.h"
#include "BMS_ProtectTask.h"
#include "drv_soft_bq76920.h"
#include <math.h>

extern BMS_Fault_t bms_fault_status;
extern BMS_SoftCheck_t bms_softcheck_status;
static BMS_BalanceStatus s_status;
static uint8_t s_initialized, s_has_stage, s_resting;
static uint16_t s_stage_transaction, s_stage_delta, s_stage_minimum;
static TickType_t s_stage_at, s_changed_at;
static volatile TickType_t s_host_at;

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint8_t apply_mask(uint8_t mask)
{
    uint8_t actual;
    if (Bq76920_SetBalanceMask(mask) != 0 || Bq76920_ReadBalanceMask(&actual) != 0 ||
        actual != mask)
    {
        s_status.known = 0U;
        s_status.reason = BMS_BALANCE_IO;
        s_status.armed = 0U;
        bms_fault_status |= BMS_FAULT_I2C;
        if (BMS_GetCurrentState() != BMS_Fault)
        {
            xEventGroupSetBits(system_eventgroup, (1U << 3));
        }
        return 5U;
    }
    s_status.actual_mask = actual;
    s_status.known = 1U;
    s_changed_at = xTaskGetTickCount();
    return 0U;
}

void BMS_BalanceHeartbeat(void)
{
    s_host_at = xTaskGetTickCount();
}

void BMS_BalanceGetStatus(BMS_BalanceStatus *status)
{
    taskENTER_CRITICAL();
    *status = s_status;
    taskEXIT_CRITICAL();
}

void BMS_BalanceEmergencyStop(uint8_t reason)
{
    s_status.armed = 0U;
    s_status.reason = reason;
    s_resting = 0U;
    if (reason == BMS_BALANCE_IO)
    {
        bms_fault_status |= BMS_FAULT_I2C;
        if (BMS_GetCurrentState() != BMS_Fault)
        {
            xEventGroupSetBits(system_eventgroup, (1U << 3));
        }
    }
    /* 失败时保持“未知”，不能把写失败当作关闭成功；后续 Service 继续尝试关闭。 */
    if (apply_mask(0U) == 0U)
    {
        s_status.reason = reason;
    }
}

static uint8_t interlock(const Bms_MonitorDataTypedef *sample)
{
    uint8_t hardware;
    BMS_Status state = BMS_GetCurrentState();
    if (bms_fault_status || bms_softcheck_status || state == BMS_Fault || state == BMS_Sleep)
    {
        return BMS_BALANCE_FAULT;
    }
    if (!(sample->CellTempturate >= 10.0f && sample->CellTempturate <= 40.0f))
    {
        return BMS_BALANCE_TEMPERATURE;
    }
    if (!(sample->CellCurrent >= -0.05f && sample->CellCurrent <= 0.5f))
    {
        return BMS_BALANCE_CURRENT;
    }
    if (Bq76920_SingleByteRead_CRC(SYS_STAT, &hardware) != 0)
    {
        return BMS_BALANCE_IO;
    }
    if (hardware & 0x3FU)
    {
        return BMS_BALANCE_FAULT;
    }
    return BMS_BALANCE_IDLE;
}

void BMS_BalanceService(void)
{
    Bms_MonitorDataTypedef sample;
    const TickType_t now = xTaskGetTickCount();
    float minimum = 10.0f, maximum = 0.0f;
    uint8_t index, chosen = 0U, actual, reason;
    if (!s_initialized)
    {
        s_status.hardware_ready = BMS_BALANCE_HARDWARE_READY;
        s_status.delta_mv = 30U;
        s_status.minimum_mv = 3600U;
        s_initialized = 1U;
        BMS_BalanceEmergencyStop(BMS_BALANCE_HARDWARE_READY ? BMS_BALANCE_IDLE
                                                            : BMS_BALANCE_UNCONFIGURED);
    }
    if (!s_status.known)
    {
        BMS_BalanceEmergencyStop(BMS_BALANCE_IO);
        return;
    }
    if (Bq76920_ReadBalanceMask(&actual) != 0)
    {
        BMS_BalanceEmergencyStop(BMS_BALANCE_IO);
        return;
    }
    if (actual != s_status.actual_mask || (actual & (actual - 1U)) != 0U)
    {
        BMS_BalanceEmergencyStop(BMS_BALANCE_IO);
        return;
    }
    if (!s_status.armed)
    {
        if (actual)
        {
            BMS_BalanceEmergencyStop(s_status.reason);
        }
        return;
    }
    if ((TickType_t)(now - s_host_at) > pdMS_TO_TICKS(BMS_BALANCE_HOST_TIMEOUT_MS))
    {
        BMS_BalanceEmergencyStop(BMS_BALANCE_HOST_LOST);
        return;
    }
    if (!BMS_CanCopyMonitor(&sample))
    {
        BMS_BalanceEmergencyStop(BMS_BALANCE_STALE);
        return;
    }
    reason = interlock(&sample);
    if (reason != BMS_BALANCE_IDLE)
    {
        BMS_BalanceEmergencyStop(reason);
        return;
    }
    for (index = 0; index < 5U; ++index)
    {
        if (!(sample.CellVoltage[index] >= 2.0f && sample.CellVoltage[index] <= 4.0f))
        {
            BMS_BalanceEmergencyStop(BMS_BALANCE_FAULT);
            return;
        }
        if (sample.CellVoltage[index] < minimum)
        {
            minimum = sample.CellVoltage[index];
        }
    }
    if (s_status.actual_mask)
    {
        for (index = 0; index < 5U; ++index)
        {
            if (s_status.actual_mask & (1U << index))
            {
                if (sample.CellVoltage[index] * 1000.0f < (float)s_status.minimum_mv ||
                    (sample.CellVoltage[index] - minimum) * 1000.0f <=
                        (float)s_status.delta_mv * 0.5f)
                {
                    (void)apply_mask(0U);
                    s_resting = 1U;
                }
            }
        }
        if (!s_status.known)
        {
            return;
        }
        if (s_status.actual_mask && (TickType_t)(now - s_changed_at) >= pdMS_TO_TICKS(4000))
        {
            (void)apply_mask(0U);
            s_resting = 1U;
        }
        if (!s_status.known)
        {
            return;
        }
        if (s_status.actual_mask)
        {
            s_status.reason = BMS_BALANCE_IDLE;
            return;
        }
    }
    if (s_resting && (TickType_t)(now - s_changed_at) < pdMS_TO_TICKS(1000))
    {
        s_status.reason = BMS_BALANCE_REST;
        return;
    }
    s_resting = 0U;
    for (index = 0; index < 5U; ++index)
    {
        if ((s_status.allowed_mask & (1U << index)) &&
            sample.CellVoltage[index] * 1000.0f >= s_status.minimum_mv &&
            (sample.CellVoltage[index] - minimum) * 1000.0f >= s_status.delta_mv &&
            sample.CellVoltage[index] > maximum)
        {
            maximum = sample.CellVoltage[index];
            chosen = (uint8_t)(1U << index);
        }
    }
    if (chosen)
    {
        if (apply_mask(chosen) == 0U)
        {
            s_status.reason = BMS_BALANCE_IDLE;
        }
    }
    else
    {
        s_status.reason = BMS_BALANCE_DELTA;
    }
}

uint8_t BMS_BalanceProcessRequest(const BSP_CAN_Frame_t *request)
{
    const uint8_t opcode = request->data[1];
    const uint16_t transaction = read_u16(request->data + 2);
    Bms_MonitorDataTypedef sample;
    uint8_t reason;
    if (!s_initialized)
    {
        BMS_BalanceService();
    }
    if (opcode == 0x32U)
    {
        if (read_u16(request->data + 4) || read_u16(request->data + 6))
        {
            return 3U;
        }
        s_has_stage = 0U;
        s_status.transaction = transaction;
        BMS_BalanceEmergencyStop(BMS_BALANCE_IDLE);
        return s_status.known ? 0U : 5U;
    }
    if (!BMS_BALANCE_HARDWARE_READY)
    {
        return 4U;
    }
    if (opcode == 0x30U)
    {
        const uint16_t delta = read_u16(request->data + 4), minimum = read_u16(request->data + 6);
        if (delta < 10U || delta > 200U || minimum < 3100U || minimum >= 4000U)
        {
            return 3U;
        }
        if (s_status.armed)
        {
            return 6U;
        }
        s_stage_delta = delta;
        s_stage_minimum = minimum;
        s_stage_transaction = transaction;
        s_stage_at = xTaskGetTickCount();
        s_has_stage = 1U;
        return 0U;
    }
    if (opcode != 0x31U || request->data[4] == 0U || (request->data[4] & 0xE0U) ||
        request->data[5] || request->data[6] || request->data[7])
    {
        return 3U;
    }
    if (!s_has_stage || transaction != s_stage_transaction ||
        (TickType_t)(xTaskGetTickCount() - s_stage_at) > pdMS_TO_TICKS(5000))
    {
        s_has_stage = 0U;
        return 3U;
    }
    s_has_stage = 0U;
    if (!BMS_CanCopyMonitor(&sample))
    {
        return 4U;
    }
    reason = interlock(&sample);
    if (reason != BMS_BALANCE_IDLE)
    {
        s_status.reason = reason;
        return reason == BMS_BALANCE_IO ? 5U : 4U;
    }
    s_status.delta_mv = s_stage_delta;
    s_status.minimum_mv = s_stage_minimum;
    s_status.allowed_mask = request->data[4];
    s_status.transaction = transaction;
    s_status.armed = 1U;
    s_resting = 0U;
    BMS_BalanceHeartbeat();
    BMS_BalanceService();
    return s_status.known && s_status.armed ? 0U : 5U;
}

static float bleed_from_path(float voltage, float resistance)
{
    return resistance > 0.0f ? voltage / resistance * 0.7f : 0.0f;
}

float BMS_BalanceBleedCurrent(const BMS_BalanceStatus *status, const float cells[5])
{
    uint8_t index;
    if (!status->known || !(BMS_BALANCE_PATH_OHM > 0.0f))
    {
        return 0.0f;
    }
    for (index = 0; index < 5U; ++index)
    {
        if (status->actual_mask & (1U << index))
        {
            return bleed_from_path(cells[index], BMS_BALANCE_PATH_OHM);
        } /* AFE 内部约 70% 均衡占空比。 */
    }
    return 0.0f;
}
