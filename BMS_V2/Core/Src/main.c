/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "FreeRTOS.h"
#include "Task.h"
#include "event_groups.h"
#include "semphr.h"
#include "Queue.h"

#include "BMS_MonitorTask.h"
#include "Bms_ProtectTask.h"
#include "BMS_Control.h"
#include "Bms_AnalysisTask.h"
#include "Bms_CommunicationTask.h"

#include "drv_soft_i2c.h"
#include "drv_soft_bq76920.h"
#include "bsp_can.h"

#include "string.h"
#include <stdio.h>
#include <stdarg.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
CAN_HandleTypeDef hcan;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;
DMA_HandleTypeDef hdma_usart1_rx;
DMA_HandleTypeDef hdma_usart1_tx;

/* USER CODE BEGIN PV */
extern BQ76920_InitTypedef BQ76920_Init;

char rx_cmd_buf[50];

EventGroupHandle_t system_eventgroup;
EventGroupHandle_t interrupt_event;
EventGroupHandle_t data_ready_event;

SemaphoreHandle_t i2c_mute;
SemaphoreHandle_t uart_mute;

QueueHandle_t xQueueForUsart1GataKeeper;

BaseType_t xReturn = pdPASS;

TimerHandle_t fault_timer;

int fault_flag=0;
volatile HAL_StatusTypeDef g_can_init_status = HAL_BUSY;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_CAN_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
/* USER CODE BEGIN PFP */
void LED_Task(void *pvParameters)
{
	while(1)
	{
		HAL_GPIO_TogglePin(LED0_GPIO_Port,LED0_Pin);
		vTaskDelay(pdMS_TO_TICKS(500));	
	}

}

void Printf(const char *fmt, ...);
void FaultTimerCallback(TimerHandle_t timer);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
	//HAL_Delay(10000);
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_CAN_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
	//BSP_CAN_Init(&hcan);
	
  /* CAN 队列、互斥量和 IRQ 在原发送任务启动后初始化。 */	
	
	i2c_mute  = xSemaphoreCreateMutex();	
	uart_mute = xSemaphoreCreateMutex();	
	
	system_eventgroup = xEventGroupCreate();	
	interrupt_event   = xEventGroupCreate();	
	data_ready_event   = xEventGroupCreate();	
	xQueueForUsart1GataKeeper = xQueueCreate(5,sizeof(uint8_t));
	
	fault_timer = xTimerCreate(
    "FaultTimer",          // Name
    pdMS_TO_TICKS(2000),    // Period: 2 seconds
    pdTRUE,                // Repeat automatically
    NULL,                  // Optional timer ID
    FaultTimerCallback     // Callback function
);
	
	SoftI2C_Init();
	HAL_GPIO_TogglePin(LED0_GPIO_Port,LED0_Pin);
	
	Bq76920_Init();
	
  HAL_UARTEx_ReceiveToIdle_DMA(&huart1,(uint8_t*)rx_cmd_buf,sizeof(rx_cmd_buf));
	__HAL_DMA_DISABLE_IT(&hdma_usart1_rx,DMA_IT_HT);		
	
	xReturn = xTaskCreate(Bms_MonitorTask,"Bms_MonitorTask",128,NULL,3,NULL);
	
	xReturn = xTaskCreate(Bms_SendTask,"Bms_SendTask",512,NULL,3,NULL);
	xReturn = xTaskCreate(Bms_ReceiveTask,"Bms_ReceiveTask",128,NULL,4,NULL);	
	
	xReturn = xTaskCreate(LED_Task,"LED_Task",128,NULL,2,NULL);
	
	xReturn = xTaskCreate(Bms_ProtectTask,"Bms_ProtectTask",256,NULL,4,NULL);	
	xReturn = xTaskCreate(Bms_AlertTask,"Bms_AlertTask",128,NULL,4,NULL);	
	xReturn = xTaskCreate(Bms_SafetyCheckTask,"Bms_SafetyCheckTask",128,NULL,3,NULL);	

	xReturn = xTaskCreate(Bms_AnalysisTask,"Bms_AnalysisTask",256,NULL,3,NULL);	
		
  xReturn = xTaskCreate(Bms_CanReceiveTask, "Bms_CanReceiveTask", 192, NULL, 4, NULL);

	vTaskStartScheduler();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief CAN Initialization Function
  * @param None
  * @retval None
  */
static void MX_CAN_Init(void)
{

  /* USER CODE BEGIN CAN_Init 0 */

  /* USER CODE END CAN_Init 0 */

  /* USER CODE BEGIN CAN_Init 1 */

  /* USER CODE END CAN_Init 1 */
  hcan.Instance = CAN1;
  hcan.Init.Prescaler = 6;
  hcan.Init.Mode = CAN_MODE_NORMAL;
  hcan.Init.SyncJumpWidth = CAN_SJW_1TQ;
  hcan.Init.TimeSeg1 = CAN_BS1_9TQ;
  hcan.Init.TimeSeg2 = CAN_BS2_2TQ;
  hcan.Init.TimeTriggeredMode = DISABLE;
  hcan.Init.AutoBusOff = ENABLE;
  hcan.Init.AutoWakeUp = DISABLE;
  hcan.Init.AutoRetransmission = ENABLE;
  hcan.Init.ReceiveFifoLocked = DISABLE;
  hcan.Init.TransmitFifoPriority = DISABLE;
  if (HAL_CAN_Init(&hcan) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN CAN_Init 2 */

  /* USER CODE END CAN_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel4_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel4_IRQn, 6, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel4_IRQn);
  /* DMA1_Channel5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel5_IRQn, 6, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel5_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, RS485_EN_Pin|RS485_PWREN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, CAN_PWREN_Pin|I2C_SCL_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, I2C_SDA_Pin|LED0_Pin|LED1_Pin|LED2_Pin
                          |LED3_Pin|LED4_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(BQ769X0_TS1_GPIO_Port, BQ769X0_TS1_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : RS485_EN_Pin RS485_PWREN_Pin BQ769X0_TS1_Pin */
  GPIO_InitStruct.Pin = RS485_EN_Pin|RS485_PWREN_Pin|BQ769X0_TS1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : CAN_PWREN_Pin */
  GPIO_InitStruct.Pin = CAN_PWREN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(CAN_PWREN_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : PB12 */
  GPIO_InitStruct.Pin = GPIO_PIN_12;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : I2C_SDA_Pin I2C_SCL_Pin */
  GPIO_InitStruct.Pin = I2C_SDA_Pin|I2C_SCL_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : LED0_Pin LED1_Pin LED2_Pin LED3_Pin
                           LED4_Pin */
  GPIO_InitStruct.Pin = LED0_Pin|LED1_Pin|LED2_Pin|LED3_Pin
                          |LED4_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 7, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
		uint8_t event = 1;
		BaseType_t higher_priority_task_woken = pdFALSE;
	
		if(huart == &huart1)
		{
			  if(strcmp(rx_cmd_buf,"Standby") == 0)
				{
						xEventGroupSetBitsFromISR(system_eventgroup,(EventBits_t)(0x01 << 0),NULL);
				}
				else if(strcmp(rx_cmd_buf,"Charge") == 0)
				{
						xEventGroupSetBitsFromISR(system_eventgroup,(EventBits_t)(0x01 << 1),NULL);				
				}
				else if(strcmp(rx_cmd_buf,"DisCharge") == 0)
				{
						xEventGroupSetBitsFromISR(system_eventgroup,(EventBits_t)(0x01 << 2),NULL);							
				}
				else if(strcmp(rx_cmd_buf,"Sleep") == 0)
				{
						xEventGroupSetBitsFromISR(system_eventgroup,(EventBits_t)(0x01 << 5),NULL);							
				}
				else if(strcmp(rx_cmd_buf,"Get SysReg") == 0)
				{		
						fault_flag = 1;
				}
				else if(strcmp(rx_cmd_buf,"Manual Reset OV") == 0)
				{		
						event = 1;
					
						xQueueSendFromISR(xQueueForUsart1GataKeeper,&event,&higher_priority_task_woken);
					
						portYIELD_FROM_ISR(higher_priority_task_woken);
				}
				else if(strcmp(rx_cmd_buf,"Manual Reset UV") == 0)
				{		
						event = 2;
					
						xQueueSendFromISR(xQueueForUsart1GataKeeper,&event,&higher_priority_task_woken);
					
						portYIELD_FROM_ISR(higher_priority_task_woken);
				}
				else if(strcmp(rx_cmd_buf,"Manual Reset SCD") == 0)
				{		
						event = 3;
					
						xQueueSendFromISR(xQueueForUsart1GataKeeper,&event,&higher_priority_task_woken);
					
						portYIELD_FROM_ISR(higher_priority_task_woken);
				}
				else if(strcmp(rx_cmd_buf,"Manual Reset OCD") == 0)
				{
						event = 4;
					
						xQueueSendFromISR(xQueueForUsart1GataKeeper,&event,&higher_priority_task_woken);
					
						portYIELD_FROM_ISR(higher_priority_task_woken);
				}
				
				memset(rx_cmd_buf, 0, sizeof(rx_cmd_buf));
				
				HAL_UARTEx_ReceiveToIdle_DMA(&huart1,(uint8_t*)rx_cmd_buf,sizeof(rx_cmd_buf));
				__HAL_DMA_DISABLE_IT(&hdma_usart1_rx,DMA_IT_HT);
		}
					
}

void FaultTimerCallback(TimerHandle_t timer)
{
    /* 配置关闭后，即便已有定时事件到达也不能自动恢复。保护任务再次复核。 */
    (void)timer;
    if (BMS_ControlAutomaticEnabled())
    {
        xEventGroupSetBits(system_eventgroup, (1U << 4));
    }
}

void Printf(const char *fmt, ...)
{
    static char buf[512];
    va_list args;
    int len;

    if (uart_mute == NULL)
        return;

    if (xSemaphoreTake(uart_mute, pdMS_TO_TICKS(100)) != pdTRUE)
        return;

    va_start(args, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (len > 0)
    {
        if (len >= (int)sizeof(buf))
            len = sizeof(buf) - 1;

        HAL_UART_Transmit(&huart1, (uint8_t *)buf, len, 100);
    }

    xSemaphoreGive(uart_mute);
}

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM1 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM1)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
