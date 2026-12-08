#ifndef BMS_BALANCE_H
#define BMS_BALANCE_H
#include "bsp_can.h"
#include <stdint.h>

/* 硬件通路确认后置 1。泄放路径总电阻（含串联电阻和开关）未知则不伪造均衡电流。 */
#define BMS_BALANCE_HARDWARE_READY 1U
#define BMS_BALANCE_PATH_OHM 0.0f
#define BMS_BALANCE_HOST_TIMEOUT_MS 5000UL

typedef enum
{
    BMS_BALANCE_IDLE = 0,
    BMS_BALANCE_DELTA = 1,
    BMS_BALANCE_MINIMUM = 2,
    BMS_BALANCE_FAULT = 3,
    BMS_BALANCE_TEMPERATURE = 4,
    BMS_BALANCE_CURRENT = 5,
    BMS_BALANCE_STALE = 6,
    BMS_BALANCE_HOST_LOST = 7,
    BMS_BALANCE_IO = 8,
    BMS_BALANCE_REST = 9,
    BMS_BALANCE_UNCONFIGURED = 10
} BMS_BalanceReason;
typedef struct
{
    uint8_t actual_mask;
    uint8_t allowed_mask;
    uint8_t hardware_ready;
    uint8_t known;
    uint8_t armed;
    uint8_t reason;
    uint16_t transaction;
    uint16_t delta_mv;
    uint16_t minimum_mv;
} BMS_BalanceStatus;

/* 只有原保护任务调用控制和 Service；ISR/CAN 接收只投递命令或更新心跳。 */
uint8_t BMS_BalanceProcessRequest(const BSP_CAN_Frame_t *request);
void BMS_BalanceService(void);
void BMS_BalanceEmergencyStop(uint8_t reason);
void BMS_BalanceHeartbeat(void);
void BMS_BalanceGetStatus(BMS_BalanceStatus *status);
float BMS_BalanceBleedCurrent(const BMS_BalanceStatus *status, const float cells[5]);
#endif
