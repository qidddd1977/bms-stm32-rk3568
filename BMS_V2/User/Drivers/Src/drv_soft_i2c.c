/* Adapted from the user's uploaded drv_soft_i2c.c.
 * STM32F103C8T6 / HAL / PB14 SCL / PB13 SDA / dedicated TIM2.
 * See README_TIM2.md for integration limits and reconstructed enum values.
 */
#include "drv_soft_i2c.h"
#include <stddef.h>

#include <string.h>
#include <stdio.h>
/* ================= GPIO Configuration ================= */

#define I2C_GPIO_PORT       GPIOB

#define I2C_SCL_PIN         GPIO_PIN_14
#define I2C_SDA_PIN         GPIO_PIN_13

/* ================= Timing Configuration ================= */

/* Half clock period: 5 us */
#define I2C_DELAY_US        5U

/* SCL clock stretching timeout */
#define I2C_TIMEOUT_US      10000U

/* This driver must exclusively own TIM2. No IRQ, DMA or HAL tick hook. */
#define I2C_TIMER_HZ         1000000U
#define I2C_WAIT_CHUNK_US    30000U
/* Emergency iteration limit, NOT a calibrated time source. */
#define I2C_POLL_LIMIT       1000000U

static uint8_t timer_owned = 0U;
static uint32_t timer_clock_hz = 0U;
static uint32_t timer_prescaler = 0U;
static SoftI2C_Status init_status = SOFT_I2C_TIMEOUT;

extern UART_HandleTypeDef huart1;

/* ================= GPIO Operations ================= */

/* Pull SCL low */
static void SCL_Low(void)
{
    HAL_GPIO_WritePin(
        I2C_GPIO_PORT,
        I2C_SCL_PIN,
        GPIO_PIN_RESET
    );
}

/* Release SCL */
static void SCL_Release(void)
{
    HAL_GPIO_WritePin(
        I2C_GPIO_PORT,
        I2C_SCL_PIN,
        GPIO_PIN_SET
    );
}

/* Pull SDA low */
static void SDA_Low(void)
{
    HAL_GPIO_WritePin(
        I2C_GPIO_PORT,
        I2C_SDA_PIN,
        GPIO_PIN_RESET
    );
}

/* Release SDA */
static void SDA_Release(void)
{
    HAL_GPIO_WritePin(
        I2C_GPIO_PORT,
        I2C_SDA_PIN,
        GPIO_PIN_SET
    );
}

/* Read SDA level */
static GPIO_PinState SDA_Read(void)
{
    return HAL_GPIO_ReadPin(
        I2C_GPIO_PORT,
        I2C_SDA_PIN
    );
}

/* Read SCL level */
static GPIO_PinState SCL_Read(void)
{
    return HAL_GPIO_ReadPin(
        I2C_GPIO_PORT,
        I2C_SCL_PIN
    );
}

/* ================= TIM2 Microsecond Time Base ================= */

static uint32_t TIM2_ClockHz(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    /* F1: APB1 divider == 1 -> PCLK1; otherwise -> 2 * PCLK1. */
    return ((RCC->CFGR & RCC_CFGR_PPRE1) == 0U)
           ? pclk1 : (2U * pclk1);
}

static SoftI2C_Status TIM2_TimebaseInit(void)
{
    uint32_t clock_hz = TIM2_ClockHz();
    uint32_t divider;

    /* Do not silently round down a non-integral MHz clock. */
    if ((HAL_RCC_GetHCLKFreq() > 72000000U) ||
        (HAL_RCC_GetPCLK1Freq() > 36000000U) ||
        (clock_hz < I2C_TIMER_HZ) || (clock_hz > 72000000U) ||
        ((clock_hz % I2C_TIMER_HZ) != 0U))
    {
        return SOFT_I2C_PARAM_ERROR;
    }

    divider = clock_hz / I2C_TIMER_HZ;
    if ((divider == 0U) || (divider > 65536U))
        return SOFT_I2C_PARAM_ERROR;

    /* Conservative conflict check before touching TIM2 or its IRQ state.
     * A disabled peripheral reserved for future use cannot be detected here.
     */
    if (timer_owned == 0U)
    {
        if (((RCC->APB1ENR & RCC_APB1ENR_TIM2EN) != 0U) ||
            ((RCC->APB1RSTR & RCC_APB1RSTR_TIM2RST) != 0U) ||
            (NVIC_GetEnableIRQ(TIM2_IRQn) != 0U) ||
            (NVIC_GetPendingIRQ(TIM2_IRQn) != 0U))
        {
            return SOFT_I2C_BUSY;
        }
        timer_owned = 1U;
    }

    /* HAL supplies RCC/GPIO support; configure this private counter directly
     * to avoid global HAL_TIM_Base_MspInit and callback dependencies.
     * No htim2, MX_TIM2_Init, TIM2_IRQHandler or HAL_TIM_MODULE_ENABLED needed.
     */
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM2_FORCE_RESET();
    __HAL_RCC_TIM2_RELEASE_RESET();

    TIM2->CR1 = 0U;
    TIM2->CR2 = 0U;
    TIM2->SMCR = 0U;           /* Internal clock, not gated/slave/external. */
    TIM2->DIER = 0U;           /* No interrupt or DMA request. */
    TIM2->CCER = 0U;           /* No pin/channel output. */
    timer_clock_hz = clock_hz;
    timer_prescaler = divider - 1U;
    TIM2->PSC = timer_prescaler;
    TIM2->ARR = 0xFFFFU;       /* F103C8 TIM2 is 16-bit, NOT 32-bit. */
    TIM2->EGR = TIM_EGR_UG;    /* Load the buffered prescaler immediately. */
    TIM2->SR = 0U;             /* Clear UIF raised by UG. */
    TIM2->CNT = 0U;
    TIM2->CR1 = TIM_CR1_CEN;   /* Continuous up-counter, CKD=0. */

    return SOFT_I2C_OK;
}

static SoftI2C_Status CheckReady(void)
{
    if (init_status != SOFT_I2C_OK)
        return init_status;

    /* Detect accidental stopping/reconfiguration, including a clock change.
     * Never repair a conflict silently while an I2C transfer is in progress.
     */
    if ((timer_owned == 0U) ||
        ((RCC->APB1ENR & RCC_APB1ENR_TIM2EN) == 0U) ||
        ((RCC->APB1RSTR & RCC_APB1RSTR_TIM2RST) != 0U) ||
        (TIM2->CR1 != TIM_CR1_CEN) || (TIM2->SMCR != 0U) ||
        (TIM2->DIER != 0U) || (TIM2->CCER != 0U) ||
        (TIM2->ARR != 0xFFFFU) || (TIM2->PSC != timer_prescaler) ||
        (TIM2_ClockHz() != timer_clock_hz))
    {
        init_status = SOFT_I2C_TIMEOUT;
    }
    return init_status;
}

/* Wait a short interval, or wait for SCL high with that timeout.
 * Count differences MUST be cast to uint16_t on this MCU.
 * Sum successive modular differences, so a normal 0xFFFF -> 0 wrap is safe.
 * Each pair of samples must be less than 65536 us apart for elapsed accuracy.
 * Preemption longer than that can lose full wraps and lengthen the wait.
 */
static SoftI2C_Status WaitUs(uint32_t us, uint8_t wait_scl)
{
    uint16_t previous;
    uint16_t now;
    uint16_t elapsed;
    uint32_t remaining = us + 1U; /* Allow for the 1 us counter phase. */
    uint32_t polls = I2C_POLL_LIMIT;
    SoftI2C_Status status = CheckReady();

    if (status != SOFT_I2C_OK)
        return status;

    previous = (uint16_t)TIM2->CNT;
    while (polls != 0U)
    {
        --polls;
        if (((RCC->APB1ENR & RCC_APB1ENR_TIM2EN) == 0U) ||
            ((TIM2->CR1 & TIM_CR1_CEN) == 0U))
            break;

        now = (uint16_t)TIM2->CNT;
        elapsed = (uint16_t)(now - previous);
        previous = now;

        /* Expiration wins over a high level first observed after the deadline. */
        if ((uint32_t)elapsed >= remaining)
            return wait_scl ? SOFT_I2C_TIMEOUT : SOFT_I2C_OK;
        remaining -= elapsed;

        if ((wait_scl != 0U) && (SCL_Read() == GPIO_PIN_SET))
            return SOFT_I2C_OK;
    }

    /* Timer not advancing, or polling could not complete within the guard.
     * Finite even if the counter and HAL/RTOS tick have both stopped.
     */
    init_status = SOFT_I2C_TIMEOUT;
    return SOFT_I2C_TIMEOUT;
}

static SoftI2C_Status DelayUs(uint32_t us)
{
    uint32_t chunk;
    SoftI2C_Status status;

    while (us != 0U)
    {
        chunk = (us > I2C_WAIT_CHUNK_US) ? I2C_WAIT_CHUNK_US : us;
        status = WaitUs(chunk, 0U);
        if (status != SOFT_I2C_OK)
            return status;
        us -= chunk;
    }
    return SOFT_I2C_OK;
}

/* ================= SCL Timeout Handling ================= */

static SoftI2C_Status WaitSCLHigh(void)
{
    SCL_Release();
    return WaitUs(I2C_TIMEOUT_US, 1U);
}

/* ================= I2C Initialization ================= */

void SoftI2C_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    /* Call once, after all system/peripheral clock configuration. */
    init_status = TIM2_TimebaseInit();
    if (init_status != SOFT_I2C_OK)
        return;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    /* Preload the output latches HIGH before enabling open-drain outputs. */
    SCL_Release();
    SDA_Release();
    GPIO_InitStruct.Pin = I2C_SCL_PIN | I2C_SDA_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(I2C_GPIO_PORT, &GPIO_InitStruct);

    /* Real counter-progress check; fails with a finite guard if CNT is stuck. */
    init_status = DelayUs(10U);
    SCL_Release();
    SDA_Release();
}

SoftI2C_Status SoftI2C_GetInitStatus(void)
{
    return CheckReady();
}

/* ================= START Condition ================= */

static SoftI2C_Status I2C_Start(void)
{
    SoftI2C_Status status;

    SDA_Release();

    status = WaitSCLHigh();

    if(status != SOFT_I2C_OK)
        return status;

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    /* Check whether the bus is idle */
    if(SDA_Read() == GPIO_PIN_RESET)
        return SOFT_I2C_BUSY;

    /* Generate START condition */
    SDA_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    SCL_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    return SOFT_I2C_OK;
}

/* ================= Repeated START Condition ================= */

static SoftI2C_Status I2C_ReStart(void)
{
    SoftI2C_Status status;

    SDA_Release();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    status = WaitSCLHigh();

    if(status != SOFT_I2C_OK)
        return status;

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    if(SDA_Read() == GPIO_PIN_RESET)
        return SOFT_I2C_BUSY;

    /* Generate repeated START */
    SDA_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    SCL_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    return SOFT_I2C_OK;
}

/* ================= STOP Condition ================= */

static SoftI2C_Status I2C_Stop(void)
{
    SoftI2C_Status status;

    SCL_Low();
    SDA_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    status = WaitSCLHigh();

    if(status != SOFT_I2C_OK)
        return status;

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    /* Generate STOP condition */
    SDA_Release();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    if(SDA_Read() == GPIO_PIN_RESET)
        return SOFT_I2C_BUSY;

    return SOFT_I2C_OK;
}

/* ================= Write One Byte ================= */

static SoftI2C_Status I2C_WriteByte(uint8_t data)
{
    uint8_t i;
    uint8_t ack;

    SoftI2C_Status status;

    for(i = 0; i < 8; i++)
    {
        SCL_Low();

        /* Set data bit */
        if(data & 0x80)
            SDA_Release();
        else
            SDA_Low();

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;

        status = WaitSCLHigh();

        if(status != SOFT_I2C_OK)
            return status;

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;

        SCL_Low();

        data <<= 1;

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;
    }

    /* Release SDA and wait for slave ACK */
    SDA_Release();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    status = WaitSCLHigh();

    if(status != SOFT_I2C_OK)
        return status;

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    ack = (SDA_Read() == GPIO_PIN_RESET);

    SCL_Low();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    if(ack)
        return SOFT_I2C_OK;

    return SOFT_I2C_NACK;
}

/* ================= Read One Byte ================= */

/*
 * send_ack = 1: Send ACK
 * send_ack = 0: Send NACK
 */

static SoftI2C_Status I2C_ReadByte(
    uint8_t *data,
    uint8_t send_ack)
{
    uint8_t i;

    SoftI2C_Status status;

    if(data == NULL)
        return SOFT_I2C_PARAM_ERROR;

    *data = 0;

    SDA_Release();

    for(i = 0; i < 8; i++)
    {
        SCL_Low();

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;

        status = WaitSCLHigh();

        if(status != SOFT_I2C_OK)
            return status;

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;

        *data <<= 1;

        if(SDA_Read() == GPIO_PIN_SET)
            *data |= 0x01;

        SCL_Low();

        status = DelayUs(I2C_DELAY_US);

        if(status != SOFT_I2C_OK)
            return status;
    }

    /* Send ACK or NACK to the slave */

    if(send_ack)
        SDA_Low();
    else
        SDA_Release();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    status = WaitSCLHigh();

    if(status != SOFT_I2C_OK)
        return status;

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    SCL_Low();

    SDA_Release();

    status = DelayUs(I2C_DELAY_US);

    if(status != SOFT_I2C_OK)
        return status;

    return SOFT_I2C_OK;
}

/* ================= General Write/Read ================= */

SoftI2C_Status SoftI2C_WriteRead(
    uint8_t addr,
    const uint8_t *tx,
    uint16_t tx_len,
    uint8_t *rx,
    uint16_t rx_len)
{
    uint16_t i;

    SoftI2C_Status status;
    SoftI2C_Status stop_status;

    if(addr > 0x7F ||
       (tx_len > 0 && tx == NULL) ||
       (rx_len > 0 && rx == NULL) ||
       (tx_len == 0 && rx_len == 0))
    {
        return SOFT_I2C_PARAM_ERROR;
    }

    status = CheckReady();
    if(status != SOFT_I2C_OK)
        return status;

    status = I2C_Start();

    if(status != SOFT_I2C_OK)
    {
        SCL_Release();
        SDA_Release();
        return status;
    }

    /* Write phase */
    if(tx_len > 0)
    {
        status = I2C_WriteByte(addr << 1);

        if(status != SOFT_I2C_OK)
            goto STOP;

        for(i = 0; i < tx_len; i++)
        {
            status = I2C_WriteByte(tx[i]);

            if(status != SOFT_I2C_OK)
                goto STOP;
        }
    }

    /* Read phase */
    if(rx_len > 0)
    {
        if(tx_len > 0)
        {
            status = I2C_ReStart();

            if(status != SOFT_I2C_OK)
                goto STOP;
        }

        status = I2C_WriteByte((addr << 1) | 0x01);

        if(status != SOFT_I2C_OK)
            goto STOP;

        for(i = 0; i < rx_len; i++)
        {
            /* Send NACK after the last received byte */
            status = I2C_ReadByte(
                &rx[i],
                (i < rx_len - 1) ? 1 : 0
            );

            if(status != SOFT_I2C_OK)
                goto STOP;
        }
    }

STOP:

    stop_status = I2C_Stop();
    /* Release lines even when STOP cannot complete (e.g. stuck SCL). */
    SCL_Release();
    SDA_Release();

    if(status == SOFT_I2C_OK)
        status = stop_status;

    return status;
}

/* ================= General Write ================= */

SoftI2C_Status SoftI2C_Write(
    uint8_t addr,
    const uint8_t *data,
    uint16_t len)
{
    return SoftI2C_WriteRead(
        addr,
        data,
        len,
        NULL,
        0
    );
}

/* ================= General Read ================= */

SoftI2C_Status SoftI2C_Read(
    uint8_t addr,
    uint8_t *data,
    uint16_t len)
{
    return SoftI2C_WriteRead(
        addr,
        NULL,
        0,
        data,
        len
    );
}

/* ================= Register Read ================= */

SoftI2C_Status SoftI2C_MemRead(
    uint8_t addr,
    uint8_t reg,
    uint8_t *data,
    uint16_t len)
{
    return SoftI2C_WriteRead(
        addr,
        &reg,
        1,
        data,
        len
    );
}

/* ================= Register Write ================= */

SoftI2C_Status SoftI2C_MemWrite(
    uint8_t addr,
    uint8_t reg,
    const uint8_t *data,
    uint16_t len)
{
    uint16_t i;
	
    SoftI2C_Status status = SOFT_I2C_OK;
    SoftI2C_Status stop_status;

    if(addr > 0x7F || (len > 0 && data == NULL))
        return SOFT_I2C_PARAM_ERROR;

    status = CheckReady();
    if(status != SOFT_I2C_OK)
        return status;

    status = I2C_Start();

    if(status != SOFT_I2C_OK)
    {
        SCL_Release();
        SDA_Release();
        return status;
    }

    status = I2C_WriteByte(addr << 1);

    if(status != SOFT_I2C_OK)
		{
				status = SOFT_I2C_ADD_ERROR;
        goto STOP_WRITE;			
		}


    status = I2C_WriteByte(reg);

    if(status != SOFT_I2C_OK)
		{
				status = SOFT_I2C_REG_ERROR;
        goto STOP_WRITE;		
		}


    for(i = 0; i < len; i++)
    {
        status = I2C_WriteByte(data[i]);

        if(status != SOFT_I2C_OK)
				{
            goto STOP_WRITE;				
				}

    }

STOP_WRITE:

    stop_status = I2C_Stop();
    /* Release lines even when STOP cannot complete (e.g. stuck SCL). */
    SCL_Release();
    SDA_Release();

    if(status == SOFT_I2C_OK)
		{
        status = stop_status;			
		}


    return status;
}

/* ================= I2C Bus Recovery ================= */

SoftI2C_Status SoftI2C_BusRecover(void)
{
    uint8_t i;
    SoftI2C_Status status = CheckReady();

    if(status != SOFT_I2C_OK)
        return status;

    SDA_Release();
    status = WaitSCLHigh();
    if(status != SOFT_I2C_OK)
        goto RECOVER_END;

    status = DelayUs(I2C_DELAY_US);
    if(status != SOFT_I2C_OK)
        goto RECOVER_END;

    if(SDA_Read() == GPIO_PIN_SET)
        goto RECOVER_END;

    /* Preserve the original bound: at most nine recovery clocks. */
    for(i = 0U; i < 9U; ++i)
    {
        SCL_Low();
        status = DelayUs(I2C_DELAY_US);
        if(status != SOFT_I2C_OK)
            goto RECOVER_END;

        status = WaitSCLHigh();
        if(status != SOFT_I2C_OK)
            goto RECOVER_END;

        status = DelayUs(I2C_DELAY_US);
        if(status != SOFT_I2C_OK)
            goto RECOVER_END;

        if(SDA_Read() == GPIO_PIN_SET)
            break;
    }

    status = I2C_Stop();
    if(status == SOFT_I2C_OK &&
       (SDA_Read() != GPIO_PIN_SET || SCL_Read() != GPIO_PIN_SET))
        status = SOFT_I2C_BUSY;

RECOVER_END:
    SCL_Release();
    SDA_Release();
    return status;
}
