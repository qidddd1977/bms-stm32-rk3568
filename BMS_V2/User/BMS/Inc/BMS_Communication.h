#ifndef BMS_COMMUNICATION_H
#define BMS_COMMUNICATION_H

#include "BMS_Monitor.h"
#include "bsp_can.h"

#define BMS_CAN_PROTOCOL_VERSION 1U
#define BMS_CAN_TELEMETRY_BASE 0x200U
#define BMS_CAN_REQUEST_ID 0x300U
#define BMS_CAN_REPLY_ID 0x301U

/* 诊断计数供 ST-Link 观察；仅描述通信，不改变保护状态。 */
typedef struct
{
    uint32_t transmitted_frames;
    uint32_t transmit_failures;
    uint32_t received_requests;
    uint32_t invalid_requests;
    uint32_t published_samples;
    uint32_t sequence;
    uint32_t validity_mask;
    uint32_t minimum_free_heap;
    uint32_t sender_stack_free;
    uint32_t receiver_stack_free;
    uint32_t protection_stack_free;
    uint32_t safety_stack_free;
    uint32_t analysis_stack_free;
} BMS_CanDiagnostics;

extern volatile BMS_CanDiagnostics g_bms_can_diagnostics;

/* 在原有发送任务中初始化一次，创建的 CAN 队列和互斥量由驱动管理。 */
HAL_StatusTypeDef BMS_CanInitialize(CAN_HandleTypeDef *handle);
/* 采集任务完成一轮采样后发布一致快照；单位沿用 V、A、摄氏度。 */
void BMS_CanPublishMonitor(const Bms_MonitorDataTypedef *sample, uint8_t valid_mask);
/* 发送四帧同序号遥测；未采集/超时数据按无效值编码，不发送假零值。 */
void BMS_CanSendTelemetry(void);
/* 接收任务校验请求；控制命令投递原保护任务，执行后异步返回带事务号的应答。 */
void BMS_CanProcessRequest(const BSP_CAN_Frame_t *frame);

uint8_t BMS_CanMonitorReady(void);
uint8_t BMS_CanCopyMonitor(Bms_MonitorDataTypedef *sample);
uint8_t BMS_CanCopyMonitorStamped(Bms_MonitorDataTypedef *sample, TickType_t *sampled_at, uint32_t *generation);
void BMS_CanCompleteRequest(uint8_t opcode, uint16_t transaction, uint8_t result);
#endif
