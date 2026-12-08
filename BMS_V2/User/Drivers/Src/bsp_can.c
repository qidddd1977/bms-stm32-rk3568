#include "bsp_can.h"
#include "queue.h"
#include "semphr.h"
#include <string.h>

static CAN_HandleTypeDef *s_can = NULL;
static QueueHandle_t s_rx_queue = NULL;
static SemaphoreHandle_t s_tx_mutex = NULL;
static volatile uint32_t s_rx_drop_count = 0;
static uint8_t s_ready = 0;

HAL_StatusTypeDef BSP_CAN_Init(CAN_HandleTypeDef *handle)
{
    CAN_FilterTypeDef filter = {0};

    if ((handle == NULL) || (handle->Instance != CAN1))
    {
        return HAL_ERROR;
    }
    if (s_ready != 0U)
    {
        return HAL_BUSY;
    }
    if (HAL_CAN_GetState(handle) != HAL_CAN_STATE_READY)
    {
        return HAL_ERROR;
    }

    s_rx_queue = xQueueCreate(BSP_CAN_RX_QUEUE_LENGTH,
                              sizeof(BSP_CAN_Frame_t));
    if (s_rx_queue == NULL)
    {
        return HAL_ERROR;
    }
    s_tx_mutex = xSemaphoreCreateMutex();
    if (s_tx_mutex == NULL)
    {
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
        return HAL_ERROR;
    }

    /* 32-bit mask layout: IDE = bit 2, RTR = bit 1. */
    /* Match all standard DATA IDs; reject extended and remote frames. */
    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0;
    filter.FilterIdLow = 0;
    filter.FilterMaskIdHigh = 0;
    filter.FilterMaskIdLow = 0x0006U;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = ENABLE;

    s_can = handle;
    s_rx_drop_count = 0;

    if (HAL_CAN_ConfigFilter(handle, &filter) != HAL_OK)
    {
        goto init_failed;
    }
    if (HAL_CAN_Start(handle) != HAL_OK)
    {
        goto init_failed;
    }
    if (HAL_CAN_ActivateNotification(
            handle, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK)
    {
        (void)HAL_CAN_Stop(handle);
        goto init_failed;
    }

    s_ready = 1;
    return HAL_OK;

init_failed:
    s_can = NULL;
    vSemaphoreDelete(s_tx_mutex);
    vQueueDelete(s_rx_queue);
    s_tx_mutex = NULL;
    s_rx_queue = NULL;
    return HAL_ERROR;
}

HAL_StatusTypeDef BSP_CAN_Send(uint16_t id,
                               const uint8_t *data,
                               uint8_t len)
{
    CAN_TxHeaderTypeDef header = {0};
    uint8_t payload[8] = {0};
    uint32_t mailbox;
    HAL_StatusTypeDef result;

    if ((s_ready == 0U) || (id > 0x7FFU) || (len > 8U) ||
        ((data == NULL) && (len != 0U)))
    {
        return HAL_ERROR;
    }

    if (xSemaphoreTake(s_tx_mutex, 0) != pdTRUE)
    {
        return HAL_BUSY;
    }

    if (HAL_CAN_GetTxMailboxesFreeLevel(s_can) == 0U)
    {
        (void)xSemaphoreGive(s_tx_mutex);
        return HAL_BUSY;
    }

    header.StdId = id;
    header.IDE = CAN_ID_STD;
    header.RTR = CAN_RTR_DATA;
    header.DLC = len;
    header.TransmitGlobalTime = DISABLE;

    if (len != 0U)
    {
        memcpy(payload, data, len);
    }

    /* HAL accesses eight bytes even if DLC is smaller: use a full buffer. */
    result = HAL_CAN_AddTxMessage(s_can, &header, payload, &mailbox);
    (void)xSemaphoreGive(s_tx_mutex);
    return result;
}

BaseType_t BSP_CAN_Receive(BSP_CAN_Frame_t *frame,
                          TickType_t wait_ticks)
{
    if ((s_ready == 0U) || (frame == NULL))
    {
        return pdFAIL;
    }
    return xQueueReceive(s_rx_queue, frame, wait_ticks);
}

uint32_t BSP_CAN_GetRxDropCount(void)
{
    return s_rx_drop_count;
}

void BSP_CAN_RxFIFO0_Handler(CAN_HandleTypeDef *handle)
{
    CAN_RxHeaderTypeDef header;
    BSP_CAN_Frame_t frame;
    uint8_t payload[8];
    uint32_t budget = 3U;
    BaseType_t higher_priority_task_woken = pdFALSE;

    if ((s_can == NULL) || (handle != s_can) || (s_rx_queue == NULL))
    {
        return;
    }

    /* A bxCAN RX FIFO holds three frames. Bound work per interrupt. */
    while ((budget != 0U) &&
           (HAL_CAN_GetRxFifoFillLevel(handle, CAN_RX_FIFO0) != 0U))
    {
        budget--;
        if (HAL_CAN_GetRxMessage(handle, CAN_RX_FIFO0,
                                 &header, payload) != HAL_OK)
        {
            break;
        }
        if ((header.IDE != CAN_ID_STD) ||
            (header.RTR != CAN_RTR_DATA) ||
            (header.StdId > 0x7FFU) || (header.DLC > 8U))
        {
            continue;
        }

        memset(&frame, 0, sizeof(frame));
        frame.id = (uint16_t)header.StdId;
        frame.len = (uint8_t)header.DLC;
        memcpy(frame.data, payload, frame.len);

        /* The queue copies the whole frame, never a pointer to this stack. */
        if (xQueueSendFromISR(s_rx_queue, &frame,
                             &higher_priority_task_woken) != pdPASS)
        {
            s_rx_drop_count++;
        }
    }

    portYIELD_FROM_ISR(higher_priority_task_woken);
}

#if BSP_CAN_DEFINE_RX_CALLBACK
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *handle)
{
    BSP_CAN_RxFIFO0_Handler(handle);
}
#endif
