#include "BMS_Control.h"
#include "BMS_Balance.h"
#include "BMS_Communication.h"
#include "BMS_Protect.h"
#include "BMS_ProtectTask.h"
#include "drv_soft_bq76920.h"
#include <string.h>

extern BMS_Fault_t bms_fault_status;
extern BMS_SoftCheck_t bms_softcheck_status;
static BMS_RecoveryConfig s_config = {3900, 3100, 3000, -3000, 0, 450, 0, 500, 1, 1};
static BMS_RecoveryConfig s_staged;
static uint8_t s_stage_mask;
static uint16_t s_stage_transaction;
static TickType_t s_stage_tick;
static uint8_t s_desired;
/* 固定环形队列不占用 RTOS 堆；临界区只复制报文，不执行 I2C。 */
static BSP_CAN_Frame_t s_requests[4];
static uint8_t s_read, s_write, s_count;

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

void BMS_ControlGetConfig(BMS_RecoveryConfig *config)
{
    taskENTER_CRITICAL();
    *config = s_config;
    taskEXIT_CRITICAL();
}

uint8_t BMS_ControlAutomaticEnabled(void)
{
    return s_config.automatic;
}
uint8_t BMS_ControlGetDesired(void)
{
    return s_desired;
}

uint8_t BMS_ControlEnqueue(const BSP_CAN_Frame_t *frame)
{
    uint8_t result = 6U;
    taskENTER_CRITICAL();
    if (s_count < 4U)
    {
        s_requests[s_write] = *frame;
        s_write = (s_write + 1U) % 4U;
        ++s_count;
        result = 0U;
    }
    taskEXIT_CRITICAL();
    if (result == 0U)
    {
        xEventGroupSetBits(system_eventgroup, (1U << 6));
    }
    return result;
}

/* 任意未清除故障、采样过期或 AFE 状态异常都禁止开启；关闭命令始终允许尝试。 */
static uint8_t can_enable(void)
{
    uint8_t status;
    if (!BMS_CanMonitorReady() || bms_fault_status != 0 || bms_softcheck_status != 0 ||
        BMS_GetCurrentState() == BMS_Fault)
    {
        return 0U;
    }
    if (Bq76920_SingleByteRead_CRC(SYS_STAT, &status) != 0 || (status & 0x3FU) != 0U)
    {
        return 0U;
    }
    /* 同时检查两方向保护条件，双路使能时也不能遗漏温度/电压检查。 */
    return BMS_HalStandbySafetyCheck() == 0 ? 1U : 0U;
}

static uint8_t set_path(uint8_t mask, uint8_t enable)
{
    uint8_t actual;
    if (enable > 1U)
    {
        return 3U;
    }
    if (enable == 0U)
    {
        s_desired &= (uint8_t)~mask;
    }
    if (enable != 0U && !can_enable())
    {
        return 4U;
    }
    if (Bq76920_UpdateFets(mask, enable ? mask : 0U) != 0)
    {
        bms_fault_status |= BMS_FAULT_I2C;
        BMS_Fault_Task();
        return 5U;
    }
    if (enable != 0U)
    {
        s_desired |= mask;
    }
    if (Bq76920_SingleByteRead_CRC(SYS_CTRL2, &actual) != 0)
    {
        return 5U;
    }
    BMS_SetEnabledState(actual & 3U);
    return 0U;
}

/* 只允许恢复窗口收窄于现有保护边界；配置不能放宽原保护阈值。 */
static uint8_t config_valid(const BMS_RecoveryConfig *config)
{
    return config->overvoltage_mv >= 3100U && config->overvoltage_mv < 4000U &&
           config->undervoltage_mv > 3000U && config->undervoltage_mv < config->overvoltage_mv &&
           config->charge_current_ma > 0 && config->charge_current_ma <= 3000 &&
           config->discharge_current_ma >= -3000 && config->discharge_current_ma < 0 &&
           config->charge_min_deci_c >= 0 && config->charge_max_deci_c <= 450 &&
           config->charge_min_deci_c < config->charge_max_deci_c &&
           config->discharge_min_deci_c >= 0 && config->discharge_max_deci_c <= 500 &&
           config->discharge_min_deci_c < config->discharge_max_deci_c && config->automatic <= 1U;
}

static uint8_t stage_config(const BSP_CAN_Frame_t *request)
{
    const uint8_t opcode = request->data[1];
    const uint16_t transaction = read_u16(request->data + 2);
    const uint16_t first = read_u16(request->data + 4);
    const uint16_t second = read_u16(request->data + 6);
    if (s_stage_mask != 0U &&
        (TickType_t)(xTaskGetTickCount() - s_stage_tick) > pdMS_TO_TICKS(5000))
    {
        s_stage_mask = 0U;
    }
    /* 必须从 0x20 开始；同一事务按 0x20..0x24 顺序提交，丢帧不产生部分配置。 */
    if (opcode == 0x20U)
    {
        if (s_stage_mask != 0U && transaction != s_stage_transaction)
        {
            return 6U;
        }
        s_staged = s_config;
        s_stage_transaction = transaction;
        s_stage_mask = 0U;
    }
    else if (transaction != s_stage_transaction || s_stage_mask == 0U)
    {
        return 3U;
    }
    s_stage_tick = xTaskGetTickCount();
    if (opcode == 0x20U && s_stage_mask == 0U)
    {
        s_staged.overvoltage_mv = first;
        s_staged.undervoltage_mv = second;
        s_stage_mask = 1U;
    }
    else if (opcode == 0x21U && s_stage_mask == 1U)
    {
        s_staged.charge_current_ma = (int16_t)first;
        s_staged.discharge_current_ma = (int16_t)second;
        s_stage_mask = 3U;
    }
    else if (opcode == 0x22U && s_stage_mask == 3U)
    {
        s_staged.charge_min_deci_c = (int16_t)first;
        s_staged.charge_max_deci_c = (int16_t)second;
        s_stage_mask = 7U;
    }
    else if (opcode == 0x23U && s_stage_mask == 7U)
    {
        s_staged.discharge_min_deci_c = (int16_t)first;
        s_staged.discharge_max_deci_c = (int16_t)second;
        s_stage_mask = 15U;
    }
    else if (opcode == 0x24U && s_stage_mask == 15U)
    {
        s_stage_mask = 0U;
        if (request->data[5] != 0U || second != 0U)
        {
            return 3U;
        }
        s_staged.automatic = request->data[4];
        if (!config_valid(&s_staged))
        {
            return 3U;
        }
        s_staged.revision = s_config.revision + 1U;
        taskENTER_CRITICAL();
        s_config = s_staged;
        taskEXIT_CRITICAL();
        if (!s_config.automatic)
        {
            (void)xTimerStop(fault_timer, 0);
        }
        else if (BMS_GetCurrentState() == BMS_Fault)
        {
            (void)xTimerStart(fault_timer, 0);
        }
    }
    else
    {
        return 3U;
    }
    return 0U;
}

uint8_t BMS_ControlRecover(void)
{
    if (!BMS_CanMonitorReady() || Bms_HalProtectRecovery() != 0)
    {
        return 4U;
    }
    /* 清除故障后再检查采样边界；仅恢复用户之前明确允许的通路。 */
    if (BMS_HalStandbySafetyCheck() != 0)
    {
        return 4U;
    }
    if (Bq76920_UpdateFets(3U, s_desired) != 0)
    {
        bms_fault_status |= BMS_FAULT_I2C;
        BMS_Fault_Task();
        return 5U;
    }
    BMS_SetEnabledState(s_desired);
    return 0U;
}

void BMS_ControlProcessPending(void)
{
    BSP_CAN_Frame_t request;
    uint8_t result;
    uint8_t opcode;
    while (1)
    {
        taskENTER_CRITICAL();
        if (s_count == 0U)
        {
            taskEXIT_CRITICAL();
            break;
        }
        request = s_requests[s_read];
        s_read = (s_read + 1U) % 4U;
        --s_count;
        taskEXIT_CRITICAL();
        opcode = request.data[1];
        if (opcode == 0x10U || opcode == 0x11U)
        {
            result = (request.data[5] || request.data[6] || request.data[7])
                         ? 3U
                         : set_path(opcode == 0x10U ? 1U : 2U, request.data[4]);
        }
        else if (opcode == 0x12U)
        {
            result = (read_u16(request.data + 4) || read_u16(request.data + 6))
                         ? 3U
                         : BMS_ControlRecover();
        }
        else if (opcode >= 0x30U && opcode <= 0x32U)
        {
            result = BMS_BalanceProcessRequest(&request);
        }
        else
        {
            result = stage_config(&request);
        }
        /* 保护任务只入应答队列，由原发送任务实际发 CAN，避免阻塞保护处理。 */
        BMS_CanCompleteRequest(opcode, read_u16(request.data + 2), result);
    }
}

uint8_t BMS_ControlGetStatus(uint8_t *register_value)
{
    uint8_t status = 0x30U | (s_config.automatic ? 8U : 0U);
    *register_value = 0xFFU;
    if (Bq76920_SingleByteRead_CRC(SYS_CTRL2, register_value) == 0)
    {
        status |= 4U | (*register_value & 3U);
    }
    return status;
}
