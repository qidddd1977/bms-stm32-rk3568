#ifndef BSP_CAN_H
#define BSP_CAN_H

#include "stm32f1xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BSP_CAN_RX_QUEUE_LENGTH
#define BSP_CAN_RX_QUEUE_LENGTH 16U
#endif

/* Set to 0 if your project already defines the HAL RX callback. */
#ifndef BSP_CAN_DEFINE_RX_CALLBACK
#define BSP_CAN_DEFINE_RX_CALLBACK 1
#endif

/* This driver exchanges Classical CAN standard DATA frames only. */
typedef struct
{
    uint16_t id;
    uint8_t len;
    uint8_t data[8];
} BSP_CAN_Frame_t;

/*
 * Call ONCE from one running task, after MX_CAN_Init().
 * No other task may use this driver until initialization completes.
 * Creates an RX queue and a TX mutex; enables filter bank 0 and FIFO0 IRQ.
 * Keep GPIO, clock, bit timing and NVIC setup in CubeMX.
 */
HAL_StatusTypeDef BSP_CAN_Init(CAN_HandleTypeDef *handle);

/*
 * Task context only. Nonblocking; HAL_BUSY means retry later.
 * id: 0..0x7FF; len: 0..8; data may be NULL only when len == 0.
 * HAL_OK means accepted by a TX mailbox, NOT acknowledged on the bus.
 * The data is copied before this function returns.
 */
HAL_StatusTypeDef BSP_CAN_Send(uint16_t id,
                               const uint8_t *data,
                               uint8_t len);

/*
 * Task context only. pdPASS: a frame was copied to *frame.
 * pdFAIL: timeout, invalid argument, or driver not initialized.
 * wait_ticks is in FreeRTOS ticks; use pdMS_TO_TICKS(ms) or portMAX_DELAY.
 * With multiple consumers, each frame is delivered to ONE consumer only.
 */
BaseType_t BSP_CAN_Receive(BSP_CAN_Frame_t *frame,
                          TickType_t wait_ticks);

/* Number of frames dropped because the SOFTWARE RX queue was full. */
uint32_t BSP_CAN_GetRxDropCount(void);

/* Forward the existing HAL FIFO0 callback here when callback macro is 0. */
void BSP_CAN_RxFIFO0_Handler(CAN_HandleTypeDef *handle);

#ifdef __cplusplus
}
#endif

#endif
