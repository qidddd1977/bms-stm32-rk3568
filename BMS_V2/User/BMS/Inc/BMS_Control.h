#ifndef BMS_CONTROL_H
#define BMS_CONTROL_H
#include "bsp_can.h"
#include <stdint.h>

/* 配置使用协议整数单位：mV、mA、0.1℃；只在 RAM 生效，重启恢复默认值。 */
typedef struct
{
    uint16_t overvoltage_mv;
    uint16_t undervoltage_mv;
    int16_t charge_current_ma;
    int16_t discharge_current_ma;
    int16_t charge_min_deci_c;
    int16_t charge_max_deci_c;
    int16_t discharge_min_deci_c;
    int16_t discharge_max_deci_c;
    uint8_t automatic;
    uint16_t revision;
} BMS_RecoveryConfig;

void BMS_ControlGetConfig(BMS_RecoveryConfig *config);
uint8_t BMS_ControlAutomaticEnabled(void);
uint8_t BMS_ControlEnqueue(const BSP_CAN_Frame_t *frame);
/* 由原保护任务调用；CAN 接收任务不直接操作 MOS。 */
void BMS_ControlProcessPending(void);
uint8_t BMS_ControlRecover(void);
uint8_t BMS_ControlGetDesired(void);
uint8_t BMS_ControlGetStatus(uint8_t *register_value);
#endif
