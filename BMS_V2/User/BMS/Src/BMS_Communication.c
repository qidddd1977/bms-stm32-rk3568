#include "BMS_Communication.h"
#include "BMS_Analysis.h"
#include "BMS_Balance.h"
#include "BMS_Control.h"
#include "BMS_Protect.h"
#include "BMS_ProtectTask.h"
#include "drv_soft_bq76920.h"
#include <string.h>

extern BMS_Fault_t bms_fault_status;
extern BMS_SoftCheck_t bms_softcheck_status;
volatile BMS_CanDiagnostics g_bms_can_diagnostics;

static Bms_MonitorDataTypedef s_sample;
static TickType_t s_sample_tick;
static uint8_t s_valid_mask;
static uint8_t s_has_sample;
static uint16_t s_sequence;
static TaskHandle_t s_sender_task;
static uint8_t s_replies[8][8];
static uint8_t s_reply_read, s_reply_write, s_reply_count;

/* 同一临界区读取数据、时间和代次，analysis 不重复积分同一次采样。 */
uint8_t BMS_CanCopyMonitorStamped(Bms_MonitorDataTypedef *sample, TickType_t *sampled_at,
                                  uint32_t *generation)
{
    uint8_t ready;
    taskENTER_CRITICAL();
    ready = s_has_sample && s_valid_mask == 0x0FU &&
            (TickType_t)(xTaskGetTickCount() - s_sample_tick) <= pdMS_TO_TICKS(1000);
    *sample = s_sample;
    *sampled_at = s_sample_tick;
    *generation = g_bms_can_diagnostics.published_samples;
    taskEXIT_CRITICAL();
    return ready;
}
uint8_t BMS_CanCopyMonitor(Bms_MonitorDataTypedef *sample)
{
    TickType_t sampled_at;
    uint32_t generation;
    return BMS_CanCopyMonitorStamped(sample, &sampled_at, &generation);
}

uint8_t BMS_CanMonitorReady(void)
{
    Bms_MonitorDataTypedef sample;
    return BMS_CanCopyMonitor(&sample);
}

static void write_u16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static void write_u32(uint8_t *data, uint32_t value)
{
    write_u16(data, (uint16_t)value);
    write_u16(data + 2, (uint16_t)(value >> 16));
}

/* 邮箱暂忙时最多等待 5 个 RTOS tick（当前 tick=10ms），不忙等、不阻塞保护任务。 */
static HAL_StatusTypeDef send_frame(uint16_t identifier, const uint8_t *data)
{
    HAL_StatusTypeDef status = HAL_ERROR;
    uint32_t attempt;
    for (attempt = 0; attempt < 5U; ++attempt)
    {
        status = BSP_CAN_Send(identifier, data, 8U);
        if (status != HAL_BUSY)
        {
            break;
        }
        vTaskDelay(1);
    }
    if (status == HAL_OK)
    {
        ++g_bms_can_diagnostics.transmitted_frames;
    }
    else
    {
        ++g_bms_can_diagnostics.transmit_failures;
    }
    return status;
}

/* 应答与周期遥测都由原发送任务发送，保护任务不等待 CAN 邮箱。 */
void BMS_CanCompleteRequest(uint8_t opcode, uint16_t transaction, uint8_t result)
{
    uint8_t reply[8] = {BMS_CAN_PROTOCOL_VERSION, 0, 0, 0, 0, 0, 0, 0};
    reply[1] = opcode;
    write_u16(reply + 2, transaction);
    reply[4] = result;
    reply[5] = (uint8_t)g_bms_can_diagnostics.validity_mask;
    write_u16(reply + 6, s_sequence);
    taskENTER_CRITICAL();
    if (s_reply_count < 8U)
    {
        memcpy(s_replies[s_reply_write], reply, 8U);
        s_reply_write = (s_reply_write + 1U) % 8U;
        ++s_reply_count;
    }
    else
    {
        ++g_bms_can_diagnostics.transmit_failures;
    }
    taskEXIT_CRITICAL();
    if (s_sender_task != NULL)
    {
        xTaskNotifyGive(s_sender_task);
    }
}

static void send_pending_replies(void)
{
    uint8_t reply[8];
    while (1)
    {
        taskENTER_CRITICAL();
        if (s_reply_count == 0U)
        {
            taskEXIT_CRITICAL();
            break;
        }
        memcpy(reply, s_replies[s_reply_read], 8U);
        s_reply_read = (s_reply_read + 1U) % 8U;
        --s_reply_count;
        taskEXIT_CRITICAL();
        (void)send_frame(BMS_CAN_REPLY_ID, reply);
        vTaskDelay(1);
    }
}

static void send_control_status(void)
{
    BMS_RecoveryConfig config;
    uint8_t payload[8] = {1, 0, 0, 0, 0, 0, 0, 0};
    uint8_t index;
    uint16_t fields[8];
    BMS_ControlGetConfig(&config);
    payload[1] = BMS_ControlGetStatus(payload + 4);
    write_u16(payload + 2, config.revision);
    payload[5] = BMS_ControlGetDesired();
    (void)send_frame(0x204U, payload);
    vTaskDelay(1);
    fields[0] = config.overvoltage_mv;
    fields[1] = config.undervoltage_mv;
    fields[2] = (uint16_t)config.charge_current_ma;
    fields[3] = (uint16_t)config.discharge_current_ma;
    fields[4] = (uint16_t)config.charge_min_deci_c;
    fields[5] = (uint16_t)config.charge_max_deci_c;
    fields[6] = (uint16_t)config.discharge_min_deci_c;
    fields[7] = (uint16_t)config.discharge_max_deci_c;
    for (index = 0; index < 4U; ++index)
    {
        write_u16(payload, config.revision);
        write_u16(payload + 2, fields[index * 2U]);
        write_u16(payload + 4, fields[index * 2U + 1U]);
        payload[6] = 1U;
        payload[7] = config.automatic;
        (void)send_frame((uint16_t)(0x210U + index), payload);
        vTaskDelay(1);
    }
}

static uint16_t percent_value(float value, uint8_t valid)
{
    return valid && value >= 0.0f && value <= 100.0f ? (uint16_t)(value * 100.0f + 0.5f) : 0xFFFFU;
}
static uint16_t capacity_value(float value)
{
    return value > 0.0f && value <= 65534.0f ? (uint16_t)(value + 0.5f) : 0xFFFFU;
}
static void send_gauge_balance(void)
{
    BMS_AnalysisResult health;
    BMS_BalanceStatus balance;
    uint8_t payload[3][8] = {{0}};
    uint8_t index;
    uint8_t flags;
    BMS_AnalysisGetResult(&health);
    BMS_BalanceGetStatus(&balance);
    flags = health.flags;
    if ((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS - health.sampled_ms) > 1000UL)
    {
        flags = (flags & ~3U) | BMS_GAUGE_INTEGRATION_GAP;
    }
    for (index = 0; index < 3U; ++index)
    {
        write_u16(payload[index], s_sequence);
    }
    write_u16(payload[0] + 2, percent_value(health.soc_percent, flags & BMS_GAUGE_SOC_VALID));
    write_u16(payload[0] + 4, percent_value(health.soh_percent, flags & BMS_GAUGE_SOH_VALID));
    payload[0][6] = flags;
    payload[0][7] = health.profile;
    write_u16(payload[1] + 2, capacity_value(health.design_capacity_mah));
    write_u16(payload[1] + 4, capacity_value(health.learned_capacity_mah));
    write_u16(payload[1] + 6,
              health.equivalent_cycles >= 0.0f && health.equivalent_cycles <= 655.34f
                  ? (uint16_t)(health.equivalent_cycles * 100.0f + 0.5f)
                  : 0xFFFFU);
    payload[2][2] = balance.actual_mask;
    payload[2][3] = balance.allowed_mask;
    payload[2][4] =
        (balance.hardware_ready ? 1U : 0U) | (balance.known ? 2U : 0U) | (balance.armed ? 4U : 0U) |
        (balance.reason == BMS_BALANCE_REST ? 8U : 0U) |
        (balance.reason >= BMS_BALANCE_FAULT && balance.reason <= BMS_BALANCE_HOST_LOST ? 16U
                                                                                        : 0U) |
        (balance.reason == BMS_BALANCE_IO ? 32U : 0U) | (health.storage_error ? 64U : 0U);
    payload[2][5] = balance.reason;
    write_u16(payload[2] + 6, balance.transaction);
    for (index = 0; index < 3U; ++index)
    {
        (void)send_frame((uint16_t)(0x220U + index), payload[index]);
        vTaskDelay(1);
    }
}

static uint16_t encode_voltage(float value)
{
    if (!(value >= 0.0f && value <= 65.534f))
    {
        return 0xFFFFU;
    }
    return (uint16_t)(value * 1000.0f + 0.5f);
}

HAL_StatusTypeDef BMS_CanInitialize(CAN_HandleTypeDef *handle)
{
    s_sender_task = xTaskGetCurrentTaskHandle();
    return BSP_CAN_Init(handle);
}

void BMS_CanPublishMonitor(const Bms_MonitorDataTypedef *sample, uint8_t valid_mask)
{
    if (sample == NULL)
    {
        return;
    }
    /* 临界区只复制少量内存，不在关中断期间执行 I2C 或 CAN 收发。 */
    taskENTER_CRITICAL();
    s_sample = *sample;
    s_sample_tick = xTaskGetTickCount();
    s_valid_mask = valid_mask & 0x0FU;
    s_has_sample = 1U;
    ++g_bms_can_diagnostics.published_samples;
    taskEXIT_CRITICAL();
}

void BMS_CanSendTelemetry(void)
{
    Bms_MonitorDataTypedef sample;
    TickType_t sampled_at;
    uint8_t valid;
    uint8_t published;
    uint8_t payload[4][8] = {{0}};
    uint16_t cells[5];
    uint16_t pack = 0xFFFFU;
    uint16_t faults;
    int32_t current = (-2147483647 - 1);
    int16_t temperature = (-32767 - 1);
    uint32_t index;

    send_pending_replies();
    taskENTER_CRITICAL();
    sample = s_sample;
    sampled_at = s_sample_tick;
    valid = s_valid_mask;
    published = s_has_sample;
    faults = (uint16_t)((uint16_t)bms_fault_status | (uint16_t)bms_softcheck_status);
    taskEXIT_CRITICAL();
    if (published == 0U || (TickType_t)(xTaskGetTickCount() - sampled_at) > pdMS_TO_TICKS(1000))
    {
        valid = 0U;
    }
    for (index = 0; index < 5U; ++index)
    {
        cells[index] = ((valid & 1U) != 0U) ? encode_voltage(sample.CellVoltage[index]) : 0xFFFFU;
        if (cells[index] == 0xFFFFU)
        {
            valid &= (uint8_t)~1U;
        }
    }
    if ((valid & 2U) != 0U)
    {
        pack = encode_voltage(sample.BatteryVoltage);
        if (pack == 0xFFFFU)
        {
            valid &= (uint8_t)~2U;
        }
    }
    if ((valid & 4U) != 0U && sample.CellCurrent > -2147483.0f && sample.CellCurrent < 2147483.0f)
    {
        const float milliamps = sample.CellCurrent * 1000.0f;
        current = (int32_t)(milliamps + (milliamps >= 0.0f ? 0.5f : -0.5f));
    }
    else
    {
        valid &= (uint8_t)~4U;
    }
    if ((valid & 8U) != 0U && sample.CellTempturate >= -100.0f && sample.CellTempturate <= 200.0f)
    {
        const float tenths = sample.CellTempturate * 10.0f;
        temperature = (int16_t)(tenths + (tenths >= 0.0f ? 0.5f : -0.5f));
    }
    else
    {
        valid &= (uint8_t)~8U;
    }
    if (valid != 0x0FU)
    {
        faults |= (uint16_t)BMS_FAULT_SENSOR;
    }
    ++s_sequence;
    g_bms_can_diagnostics.sequence = s_sequence;
    g_bms_can_diagnostics.validity_mask = valid;
    for (index = 0; index < 4U; ++index)
    {
        write_u16(payload[index], s_sequence);
    }
    for (index = 0; index < 3U; ++index)
    {
        write_u16(payload[0] + 2U + index * 2U, cells[index]);
    }
    write_u16(payload[1] + 2, cells[3]);
    write_u16(payload[1] + 4, cells[4]);
    write_u16(payload[1] + 6, pack);
    write_u32(payload[2] + 2, (uint32_t)current);
    write_u16(payload[2] + 6, (uint16_t)temperature);
    payload[3][2] = BMS_CAN_PROTOCOL_VERSION;
    payload[3][3] = valid | 0x10U; /* bit4：软件运行/告警状态可报告。 */
    write_u16(payload[3] + 4, faults);
    payload[3][6] = (uint8_t)BMS_GetCurrentState();
    for (index = 0; index < 4U; ++index)
    {
        if (send_frame((uint16_t)(BMS_CAN_TELEMETRY_BASE + index), payload[index]) != HAL_OK)
        {
            break; /* 缺帧周期由上位机丢弃，不能与下一周期混合。 */
        }
        vTaskDelay(1);
    }
    send_control_status();
    send_gauge_balance();
    g_bms_can_diagnostics.minimum_free_heap = xPortGetMinimumEverFreeHeapSize();
    g_bms_can_diagnostics.sender_stack_free = uxTaskGetStackHighWaterMark(NULL);
}

void BMS_CanProcessRequest(const BSP_CAN_Frame_t *frame)
{
    uint8_t opcode, result = 0U;
    uint16_t transaction = 0U;
    if (frame == NULL || frame->id != BMS_CAN_REQUEST_ID)
    {
        return;
    }
    ++g_bms_can_diagnostics.received_requests;
    opcode = frame->len >= 2U ? frame->data[1] : 0U;
    if (frame->len >= 4U)
    {
        transaction = (uint16_t)frame->data[2] | ((uint16_t)frame->data[3] << 8);
    }
    if (frame->len != 8U || frame->data[0] != BMS_CAN_PROTOCOL_VERSION)
    {
        result = 1U;
    }
    else if (opcode == 1U || opcode == 2U || opcode == 3U)
    {
        result = 0U;
        if (opcode == 1U)
        {
            BMS_BalanceHeartbeat();
        }
    }
    else if ((opcode >= 0x10U && opcode <= 0x12U) || (opcode >= 0x20U && opcode <= 0x24U) ||
             (opcode >= 0x30U && opcode <= 0x32U))
    {
        result = BMS_ControlEnqueue(frame);
        if (result == 0U)
        {
            return;
        } /* 执行后再应答，不能把入队等同硬件成功。 */
    }
    else
    {
        result = 2U;
    }
    if (result != 0U)
    {
        ++g_bms_can_diagnostics.invalid_requests;
    }
    BMS_CanCompleteRequest(opcode, transaction, result);
    g_bms_can_diagnostics.receiver_stack_free = uxTaskGetStackHighWaterMark(NULL);
}
