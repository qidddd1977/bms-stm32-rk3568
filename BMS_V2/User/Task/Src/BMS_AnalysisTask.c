#include "BMS_AnalysisTask.h"
#include "BMS_Analysis.h"
#include "BMS_Balance.h"
#include "BMS_Communication.h"
#include "BMS_Control.h"
#include "BMS_Protect.h"
#include "BMS_ProtectTask.h"
#include <math.h>
extern BMS_Fault_t bms_fault_status;
extern BMS_SoftCheck_t bms_softcheck_status;

void Bms_AnalysisUpdata(void)
{
    static uint32_t last_generation;
    Bms_MonitorDataTypedef sample;
    BMS_BalanceStatus balance;
    TickType_t sampled_at;
    uint32_t generation;
    uint8_t ready = BMS_CanCopyMonitorStamped(&sample, &sampled_at, &generation);
    BMS_BalanceGetStatus(&balance);
    if (!ready || !balance.known)
    {
        BMS_AnalysisUpdate(NULL, xTaskGetTickCount() * portTICK_PERIOD_MS, 0U, 0U, 0U, 0.0f);
        return;
    }
    if (generation == last_generation)
    {
        return;
    }
    last_generation = generation;
    Bms_GetCellVoltageMinMax();
    BMS_AnalysisUpdate(&sample, sampled_at * portTICK_PERIOD_MS, 1U,
                       (uint16_t)bms_fault_status | (uint16_t)bms_softcheck_status,
                       balance.actual_mask, BMS_BalanceBleedCurrent(&balance, sample.CellVoltage));
    /* 只有健康静置且两路均未被用户使能时写 Flash，保护任务不执行擦写。 */
    if (!BMS_ControlGetDesired() && !balance.armed && !balance.actual_mask && !bms_fault_status &&
        !bms_softcheck_status && fabsf(sample.CellCurrent) < 0.02f)
    {
        BMS_AnalysisSaveLearning();
    }
}

void Bms_AnalysisTask(void *pvParameters)
{
    (void)pvParameters;
    BMS_AnalysisConfigure(BMS_ANALYSIS_DESIGN_MAH, BMS_ANALYSIS_PROFILE);
    BMS_AnalysisLoadLearning();
    while (1)
    {
        (void)xEventGroupWaitBits(data_ready_event, 0x3FU, pdTRUE, pdFALSE, pdMS_TO_TICKS(250));
        Bms_AnalysisUpdata();
        g_bms_can_diagnostics.analysis_stack_free = uxTaskGetStackHighWaterMark(NULL);
    }
}
