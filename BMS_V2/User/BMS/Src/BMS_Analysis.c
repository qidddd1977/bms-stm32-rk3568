#include "BMS_Analysis.h"
#include "BMS_Communication.h"
#include "FreeRTOS.h"
#include "main.h"
#include "task.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

Bms_AnalysisDataTypedef Bms_AnalysisData;
static BMS_AnalysisResult s_result;
static float s_design_mah;
static uint8_t s_profile, s_initialized, s_has_previous, s_has_anchor, s_pending_save;
static uint8_t s_uncompensated_bleed;
static uint32_t s_result_sampled_ms;
static uint32_t s_last_save_attempt_ms;
static uint8_t s_attempted_save;
static uint32_t s_previous_ms, s_rest_ms, s_log_sequence;
static float s_previous_current, s_discharged_mah, s_segment_mah, s_saved_cycles;
static float s_soc[5], s_full_mah[5], s_anchor_soc[5], s_previous_voltage[5];

/* 通用近似 OCV 曲线：0..100%，步进 5%。应由实际电芯静置标定数据替换。
 * 负载电压不直接映射 SOC；首次静置 30s 给近似初值，容量学习要求两次长静置。 */
static const float s_ocv_liion[21] = {3.00f, 3.30f, 3.45f, 3.55f, 3.62f, 3.67f, 3.71f,
                                      3.74f, 3.77f, 3.80f, 3.83f, 3.86f, 3.89f, 3.92f,
                                      3.95f, 3.98f, 4.02f, 4.06f, 4.10f, 4.15f, 4.20f};

static float limit(float value, float low, float high)
{
    if (value < low)
    {
        return low;
    }
    if (value > high)
    {
        return high;
    }
    return value;
}
static float ocv_soc(float voltage)
{
    uint8_t index;
    if (voltage <= s_ocv_liion[0])
    {
        return 0.0f;
    }
    for (index = 1U; index < 21U; ++index)
    {
        if (voltage <= s_ocv_liion[index])
        {
            return (index - 1U) * 5.0f + (voltage - s_ocv_liion[index - 1U]) * 5.0f /
                                             (s_ocv_liion[index] - s_ocv_liion[index - 1U]);
        }
    }
    return 100.0f;
}

void Bms_GetCellVoltageMinMax(void)
{
    Bms_MonitorDataTypedef sample;
    uint8_t index;
    float minimum, maximum;
    if (!BMS_CanCopyMonitor(&sample))
    {
        return;
    }
    maximum = minimum = sample.CellVoltage[0];
    for (index = 1U; index < 5U; ++index)
    {
        if (sample.CellVoltage[index] > maximum)
        {
            maximum = sample.CellVoltage[index];
        }
        if (sample.CellVoltage[index] < minimum)
        {
            minimum = sample.CellVoltage[index];
        }
    }
    /* 两个保护参考值同时发布，避免任务切换时读到新旧混合的极值。 */
    taskENTER_CRITICAL();
    Bms_AnalysisData.CellVoltage_Max = maximum;
    Bms_AnalysisData.CellVoltage_Min = minimum;
    taskEXIT_CRITICAL();
}

void BMS_AnalysisConfigure(float design_mah, uint8_t profile)
{
    uint8_t index;
    s_design_mah = (design_mah >= 100.0f && design_mah <= 60000.0f) ? design_mah : 0.0f;
    s_profile = profile == 1U ? 1U : 0U;
    s_initialized = s_has_previous = s_has_anchor = s_pending_save = 0U;
    s_uncompensated_bleed = 0U;
    s_attempted_save = 0U;
    s_previous_ms = s_rest_ms = s_log_sequence = 0U;
    s_discharged_mah = s_segment_mah = s_saved_cycles = 0.0f;
    for (index = 0; index < 5U; ++index)
    {
        s_full_mah[index] = 0.0f;
        s_soc[index] = 0.0f;
    }
    memset(&s_result, 0, sizeof(s_result));
    s_result.design_capacity_mah = s_design_mah;
    s_result.profile = s_profile;
}

/* 容量学习：两次 30 分钟静置 OCV 间，连续无充电、无均衡的放电量 / OCV SOC 差。
 * 各单体 SOC 差均须 >=50%，15..35℃，容量落在额定的 20..120% 才接受。
 * 首次直接采用，后续 0.2 权重平滑；SOH 以最弱电芯容量/设计容量计算。 */
static void learn_capacity(const Bms_MonitorDataTypedef *sample)
{
    float endpoints[5], measured[5];
    uint8_t index, accept = s_has_anchor;
    for (index = 0; index < 5U; ++index)
    {
        float difference;
        endpoints[index] = ocv_soc(sample->CellVoltage[index]);
        difference = s_anchor_soc[index] - endpoints[index];
        measured[index] = difference > 0.0f ? s_segment_mah * 100.0f / difference : 0.0f;
        if (difference < 50.0f || measured[index] < s_design_mah * 0.2f ||
            measured[index] > s_design_mah * 1.2f)
        {
            accept = 0U;
        }
    }
    if (accept)
    {
        for (index = 0; index < 5U; ++index)
        {
            s_full_mah[index] = s_full_mah[index] > 0.0f
                                    ? 0.8f * s_full_mah[index] + 0.2f * measured[index]
                                    : measured[index];
        }
        s_pending_save = 1U;
        s_has_anchor = 0U;
    }
    /* 首次或本段已完成后建立新锚点；尚未达到足够 SOC 跨度时保留原锚点。 */
    if (!s_has_anchor)
    {
        memcpy(s_anchor_soc, endpoints, sizeof(endpoints));
        s_has_anchor = 1U;
        s_segment_mah = 0.0f;
    }
    for (index = 0; index < 5U; ++index)
    {
        s_soc[index] = endpoints[index];
    }
}

static void publish_result(uint8_t flags)
{
    BMS_AnalysisResult result;
    uint8_t index;
    float minimum_soc = 100.0f, minimum_capacity = 1.0e9f;
    memset(&result, 0, sizeof(result));
    result.sampled_ms = s_result_sampled_ms;
    result.profile = s_profile;
    result.design_capacity_mah = s_design_mah;
    result.storage_error = s_result.storage_error;
    for (index = 0; index < 5U; ++index)
    {
        if (s_soc[index] < minimum_soc)
        {
            minimum_soc = s_soc[index];
        }
        if (s_full_mah[index] < minimum_capacity)
        {
            minimum_capacity = s_full_mah[index];
        }
    }
    if (s_initialized)
    {
        flags |= BMS_GAUGE_SOC_VALID;
        result.soc_percent = minimum_soc;
    }
    if (minimum_capacity > 0.0f && s_design_mah > 0.0f)
    {
        flags |= BMS_GAUGE_SOH_VALID;
        result.learned_capacity_mah = minimum_capacity;
        result.soh_percent = limit(minimum_capacity * 100.0f / s_design_mah, 0.0f, 100.0f);
    }
    if (s_has_anchor)
    {
        flags |= BMS_GAUGE_LEARNING;
    }
    result.equivalent_cycles = s_design_mah > 0.0f ? s_discharged_mah / s_design_mah : 0.0f;
    result.flags = flags;
    taskENTER_CRITICAL();
    s_result = result;
    taskEXIT_CRITICAL();
}

void BMS_AnalysisUpdate(const Bms_MonitorDataTypedef *sample, uint32_t sampled_ms, uint8_t valid,
                        uint16_t faults, uint8_t balance_mask, float bleed_current_a)
{
    uint32_t elapsed = 0U;
    uint8_t index, stable = 1U;
    uint8_t flags = 0U;
    float current, average, rest_current;
    s_result_sampled_ms = sampled_ms;
    if (s_profile == 0U || s_design_mah == 0.0f)
    {
        publish_result(0U);
        return;
    }
    flags = BMS_GAUGE_CONFIGURED | BMS_GAUGE_OCV_APPROXIMATE;
    if (!valid || sample == NULL ||
        !(sample->CellCurrent >= -40.0f && sample->CellCurrent <= 40.0f) ||
        !(sample->CellTempturate >= -40.0f && sample->CellTempturate <= 85.0f))
    {
        s_has_previous = s_initialized = s_has_anchor = 0U;
        s_rest_ms = 0U;
        publish_result(flags | BMS_GAUGE_INTEGRATION_GAP);
        return;
    }
    for (index = 0; index < 5U; ++index)
    {
        if (!(sample->CellVoltage[index] >= 2.0f && sample->CellVoltage[index] <= 4.5f))
        {
            s_has_previous = s_initialized = s_has_anchor = 0U;
            s_rest_ms = 0U;
            publish_result(flags | BMS_GAUGE_INTEGRATION_GAP);
            return;
        }
    }
    current = (sample->CellCurrent - BMS_ANALYSIS_CURRENT_OFFSET_A) * BMS_ANALYSIS_CURRENT_SIGN;
    if (fabsf(current) < 0.005f)
    {
        current = 0.0f;
    }
    rest_current = s_design_mah / 100000.0f; /* C/100，mAh 转 A。 */
    if (s_has_previous)
    {
        elapsed = sampled_ms - s_previous_ms; /* uint32 自然回绕。 */
        if (elapsed == 0U)
        {
            return;
        } /* 同一采样不能被重复积分。 */
        if (elapsed > 1000U)
        {
            elapsed = 0U;
            s_initialized = s_has_anchor = 0U;
            s_rest_ms = 0U;
            flags |= BMS_GAUGE_INTEGRATION_GAP;
        }
        for (index = 0; index < 5U; ++index)
        {
            if (fabsf(sample->CellVoltage[index] - s_previous_voltage[index]) > 0.003f)
            {
                stable = 0U;
            }
        }
    }
    average = s_has_previous ? (s_previous_current + current) * 0.5f : current;
    if (elapsed > 0U)
    {
        const float discharge = average < 0.0f ? -average * (float)elapsed / 3600.0f : 0.0f;
        s_discharged_mah += discharge;
        if (s_has_anchor)
        {
            s_segment_mah += discharge;
        }
        if (s_initialized)
        {
            for (index = 0; index < 5U; ++index)
            {
                const float capacity = s_full_mah[index] > 0.0f ? s_full_mah[index] : s_design_mah;
                float cell_current = average;
                if ((balance_mask & (1U << index)) != 0U && bleed_current_a > 0.0f)
                {
                    cell_current -= bleed_current_a;
                }
                if (cell_current > 0.0f)
                {
                    cell_current *= 0.995f;
                }
                s_soc[index] = limit(s_soc[index] + cell_current * (float)elapsed * 100.0f /
                                                        (3600.0f * capacity),
                                     0.0f, 100.0f);
            }
        }
    }
    if (balance_mask && !(bleed_current_a > 0.0f))
    {
        s_uncompensated_bleed = 1U;
    }
    if (faults || balance_mask || current > rest_current || sample->CellTempturate < 15.0f ||
        sample->CellTempturate > 35.0f)
    {
        s_has_anchor = 0U;
        s_segment_mah = 0.0f;
    }
    if (fabsf(current) <= rest_current && balance_mask == 0U && faults == 0U && stable)
    {
        if (s_rest_ms < BMS_ANALYSIS_LEARNING_REST_MS)
        {
            s_rest_ms += elapsed;
        }
        flags |= BMS_GAUGE_RESTING;
        if ((!s_initialized || s_uncompensated_bleed) && s_rest_ms >= BMS_ANALYSIS_INITIAL_REST_MS)
        {
            for (index = 0; index < 5U; ++index)
            {
                s_soc[index] = ocv_soc(sample->CellVoltage[index]);
            }
            s_initialized = 1U;
            s_uncompensated_bleed = 0U;
        }
        if (s_rest_ms >= BMS_ANALYSIS_LEARNING_REST_MS && sample->CellTempturate >= 15.0f &&
            sample->CellTempturate <= 35.0f)
        {
            learn_capacity(sample);
        }
    }
    else
    {
        s_rest_ms = 0U;
    }
    s_previous_ms = sampled_ms;
    s_previous_current = current;
    s_has_previous = 1U;
    memcpy(s_previous_voltage, sample->CellVoltage, sizeof(s_previous_voltage));
    if (s_uncompensated_bleed)
    {
        flags |= BMS_GAUGE_BALANCE_UNCOMPENSATED;
    }
    publish_result(flags);
}

void BMS_AnalysisGetResult(BMS_AnalysisResult *result)
{
    taskENTER_CRITICAL();
    *result = s_result;
    taskEXIT_CRITICAL();
}

/* STM32F103C8 最后两个 1KB 页专用于学习记录；Keil ROM 上限必须同步设为 0xF800。
 * 不存 SOC 初值：离线时间不可知，重启后重新静置初始化，避免沿用过期电量。 */
#ifndef BMS_ANALYSIS_FLASH_BASE
#define BMS_ANALYSIS_FLASH_BASE ((uintptr_t)0x0800F800UL)
#endif
#define LEARN_MAGIC 0x534F4831UL
#define LEARN_COMMIT 0xA55A3CC3UL
typedef struct
{
    uint32_t word[16];
} LearningRecord;
typedef char RecordMustBe64Bytes[(sizeof(LearningRecord) == 64U) ? 1 : -1];
static int s_latest_slot = -1;

static uint32_t record_crc(const LearningRecord *record)
{
    uint32_t crc = 0xFFFFFFFFUL;
    uint8_t index, bit;
    for (index = 0; index < 56U; ++index)
    {
        crc ^= ((const uint8_t *)record)[index];
        for (bit = 0; bit < 8U; ++bit)
        {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0U);
        }
    }
    return ~crc;
}

static const LearningRecord *flash_record(uint8_t slot)
{
    return (const LearningRecord *)(BMS_ANALYSIS_FLASH_BASE +
                                    (uintptr_t)slot * sizeof(LearningRecord));
}

static uint8_t record_valid(const LearningRecord *record)
{
    uint8_t index;
    if (record->word[0] != LEARN_MAGIC || record->word[15] != LEARN_COMMIT ||
        record->word[14] != record_crc(record) ||
        record->word[2] != (uint32_t)(s_design_mah * 10.0f + 0.5f) || record->word[3] != s_profile)
    {
        return 0U;
    }
    for (index = 0; index < 5U; ++index)
    {
        if (record->word[4U + index] < s_design_mah * 2.0f ||
            record->word[4U + index] > s_design_mah * 12.0f)
        {
            return 0U;
        }
    }
    return 1U;
}

void BMS_AnalysisLoadLearning(void)
{
    uint8_t slot, index;
    s_latest_slot = -1;
    if (!s_profile || s_design_mah <= 0.0f)
    {
        return;
    }
    for (slot = 0; slot < 32U; ++slot)
    {
        const LearningRecord *record = flash_record(slot);
        if (record_valid(record) &&
            (s_latest_slot < 0 || (int32_t)(record->word[1] - s_log_sequence) > 0))
        {
            s_latest_slot = slot;
            s_log_sequence = record->word[1];
        }
    }
    if (s_latest_slot >= 0)
    {
        const LearningRecord *record = flash_record((uint8_t)s_latest_slot);
        for (index = 0; index < 5U; ++index)
        {
            s_full_mah[index] = record->word[4U + index] / 10.0f;
        }
        s_discharged_mah = (float)record->word[9];
        s_saved_cycles = s_discharged_mah / s_design_mah;
    }
    publish_result(BMS_GAUGE_CONFIGURED | BMS_GAUGE_OCV_APPROXIMATE);
}

void BMS_AnalysisSaveLearning(void)
{
    LearningRecord record;
    FLASH_EraseInitTypeDef erase;
    uint32_t page_error;
    int slot = -1;
    uint8_t index, word;
    uint8_t ok = 1U;
    uintptr_t address;
    if (!s_profile || s_design_mah <= 0.0f)
    {
        return;
    }
    if (s_attempted_save && (uint32_t)(s_result_sampled_ms - s_last_save_attempt_ms) < 60000UL)
    {
        return;
    }
    if (!s_pending_save && s_discharged_mah / s_design_mah - s_saved_cycles < 1.0f)
    {
        return;
    }
    for (index = 0; index < 5U; ++index)
    {
        if (!(s_full_mah[index] > 0.0f))
        {
            return;
        }
    }
    if (!s_profile || s_design_mah <= 0.0f)
    {
        return;
    }
    for (index = 0; index < 32U; ++index)
    {
        const LearningRecord *candidate = flash_record(index);
        uint8_t empty = 1U;
        for (word = 0; word < 16U; ++word)
        {
            if (candidate->word[word] != 0xFFFFFFFFUL)
            {
                empty = 0U;
                break;
            }
        }
        if (empty)
        {
            slot = index;
            break;
        }
    }
    s_attempted_save = 1U;
    s_last_save_attempt_ms = s_result_sampled_ms;
    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        s_result.storage_error = 1U;
        return;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);
    if (slot < 0)
    {
        /* 仅擦除不含最新有效记录的页，任何时刻至少保留一份旧记录。 */
        slot = s_latest_slot >= 16 ? 0 : 16;
        memset(&erase, 0, sizeof(erase));
        erase.TypeErase = FLASH_TYPEERASE_PAGES;
        erase.PageAddress = BMS_ANALYSIS_FLASH_BASE + (uintptr_t)(slot / 16) * 1024U;
        erase.NbPages = 1U;
        if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
        {
            ok = 0U;
        }
    }
    memset(&record, 0, sizeof(record));
    record.word[0] = LEARN_MAGIC;
    record.word[1] = s_log_sequence + 1U;
    record.word[2] = (uint32_t)(s_design_mah * 10.0f + 0.5f);
    record.word[3] = s_profile;
    for (index = 0; index < 5U; ++index)
    {
        record.word[4U + index] = (uint32_t)(s_full_mah[index] * 10.0f + 0.5f);
    }
    record.word[9] = (uint32_t)limit(s_discharged_mah, 0.0f, 4000000000.0f);
    record.word[14] = record_crc(&record);
    record.word[15] = LEARN_COMMIT;
    address = BMS_ANALYSIS_FLASH_BASE + (uintptr_t)slot * sizeof(record);
    for (word = 0; word < 16U && ok; ++word)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + word * 4U, record.word[word]) !=
            HAL_OK)
        {
            ok = 0U;
        }
    }
    (void)HAL_FLASH_Lock();
    if (ok && record_valid(flash_record((uint8_t)slot)))
    {
        s_latest_slot = slot;
        s_log_sequence = record.word[1];
        s_pending_save = 0U;
        s_saved_cycles = s_discharged_mah / s_design_mah;
        s_result.storage_error = 0U;
    }
    else
    {
        s_result.storage_error = 1U;
    }
}
