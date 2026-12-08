#ifndef BMS_ANALYSIS_H
#define BMS_ANALYSIS_H
#include "BMS_Monitor.h"
#include <stdint.h>

/* 需按实际电芯填写。0 表示尚未标定，不伪造容量或化学体系。
 * profile=1 是通用 4.2V 锂离子近似曲线，不是电芯厂家标定曲线。 */
#define BMS_ANALYSIS_PROFILE 1U
#define BMS_ANALYSIS_DESIGN_MAH 2900.0f
#define BMS_ANALYSIS_CURRENT_SIGN 1.0f /* 沿用原工程：正充、负放。带载时应核对极性。 */
#define BMS_ANALYSIS_CURRENT_OFFSET_A 0.0f
#define BMS_ANALYSIS_INITIAL_REST_MS 30000UL
#define BMS_ANALYSIS_LEARNING_REST_MS 1800000UL

enum
{
    BMS_GAUGE_SOC_VALID = 1U,
    BMS_GAUGE_SOH_VALID = 2U,
    BMS_GAUGE_CONFIGURED = 4U,
    BMS_GAUGE_OCV_APPROXIMATE = 8U,
    BMS_GAUGE_INTEGRATION_GAP = 16U,
    BMS_GAUGE_BALANCE_UNCOMPENSATED = 32U,
    BMS_GAUGE_LEARNING = 64U,
    BMS_GAUGE_RESTING = 128U
};
typedef struct
{
    float CellVoltage_Max;
    float CellVoltage_Min;
} Bms_AnalysisDataTypedef;

typedef struct
{
    uint32_t sampled_ms;
    float soc_percent;
    float soh_percent;
    float design_capacity_mah;
    float learned_capacity_mah;
    float equivalent_cycles;
    uint8_t flags;
    uint8_t profile;
    uint8_t storage_error;
} BMS_AnalysisResult;

extern Bms_AnalysisDataTypedef Bms_AnalysisData;
void Bms_GetCellVoltageMinMax(void);
/* 初始化/配置只在 analysis 任务启动时调用。容量单位 mAh，profile 为曲线编号。 */
void BMS_AnalysisConfigure(float design_mah, uint8_t profile);
/* 纯算法输入：一致采样、采样时间 ms、有效性、故障位、实际均衡通道及估计泄放电流 A。 */
void BMS_AnalysisUpdate(const Bms_MonitorDataTypedef *sample, uint32_t sampled_ms, uint8_t valid,
                        uint16_t faults, uint8_t balance_mask, float bleed_current_a);
void BMS_AnalysisGetResult(BMS_AnalysisResult *result);
/* 仅在通路关闭且静置时保存已学习容量；循环日志、CRC 和最后提交字防止半写记录生效。 */
void BMS_AnalysisLoadLearning(void);
void BMS_AnalysisSaveLearning(void);
#endif
