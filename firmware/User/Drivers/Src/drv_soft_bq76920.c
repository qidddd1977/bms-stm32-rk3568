#include "drv_soft_bq76920.h"
#include "drv_soft_i2c.h"

#include "math.h"
#include "stdio.h"
#include "string.h"

#include "FreeRTOS.h"
#include "main.h"
#include "semphr.h"

BQ76920_InitTypedef BQ76920_Init;
BQ76920_MonitorDataTypedef BQ76920_MonitorData;
uint8_t BQ76920_MonitorValidMask;

extern UART_HandleTypeDef huart1;

int8_t Bq76920_CRC_Check(uint16_t crc_data, uint8_t crc_recv)
{
    uint8_t crc = 0x00;
    uint8_t byte;
    uint8_t i, j;
    uint8_t len = (crc_data > 0xFF) ? 2 : 1;

    for (i = 0; i < len; i++)
    {
        byte = (len == 2 && i == 0) ? (uint8_t)(crc_data >> 8) : (uint8_t)crc_data;

        crc ^= byte;

        for (j = 0; j < 8; j++)
        {
            if (crc & 0x80)
            {
                crc = (crc << 1) ^ 0x07;
            }
            else
            {
                crc <<= 1;
            }
        }
    }

    return (crc == crc_recv) ? 0 : -1;
}

static uint8_t BQ76920_CRC8(uint8_t *ptr, uint8_t len)
{
    uint8_t i;
    uint8_t crc = 0x00;

    while (len--)
    {
        for (i = 0x80; i != 0; i >>= 1)
        {
            if (crc & 0x80)
            {
                crc = (crc << 1) ^ 0x07;
            }
            else
            {
                crc <<= 1;
            }

            if (*ptr & i)
            {
                crc ^= 0x07;
            }
        }

        ptr++;
    }

    return crc;
}

float NTC_GetTemperature(float resistance)
{
    float temp;

    if (resistance <= 0.0f)
    {
        return -999.0f;
    }

    temp = 1.0f / (1.0f / 298.15f + logf(resistance / 10000.0f) / 3950.0f);

    return temp - 273.15f;
}

int8_t Bq76920_SingleByteRead_CRC(uint8_t reg, uint8_t *data)
{
    uint8_t rx_buf[2];

    SoftI2C_Status i2c_state;

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemRead(BQ76920_ADDRESS, reg, rx_buf, 2);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    if (Bq76920_CRC_Check((uint16_t)0x11 << 8 | rx_buf[0], rx_buf[1]) == -1)
    {
        return BQ76920_CRC_ERROR;
    }

    data[0] = rx_buf[0];

    return BQ76920_I2C_OK;
}

int8_t Bq76920_SingleWordRead_CRC(uint8_t reg, uint16_t *data)
{
    uint8_t rx_buf[4];

    SoftI2C_Status i2c_state;

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemRead(BQ76920_ADDRESS, reg, rx_buf, 4);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    if (Bq76920_CRC_Check((uint16_t)0x11 << 8 | rx_buf[0], rx_buf[1]) == -1)
    {
        return BQ76920_CRC_ERROR;
    }

    if (Bq76920_CRC_Check(rx_buf[2], rx_buf[3]) == -1)
    {
        return BQ76920_CRC_ERROR;
    }

    *data = ((uint16_t)rx_buf[0] << 8) + rx_buf[2];

    return BQ76920_I2C_OK;
}

int8_t Bq76920_BlockRead_CRC(uint8_t reg, uint8_t *data, uint16_t len)
{
    uint8_t rx_buf[len * 2];

    SoftI2C_Status i2c_state;

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemRead(BQ76920_ADDRESS, reg, rx_buf, len * 2);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    if (Bq76920_CRC_Check((uint16_t)0x11 << 8 | rx_buf[0], rx_buf[1]) == -1)
    {
        return BQ76920_CRC_ERROR;
    }

    for (int i = 1; i < len; i++)
    {
        if (Bq76920_CRC_Check(rx_buf[i * 2], rx_buf[i * 2 + 1]) == -1)
        {
            return BQ76920_CRC_ERROR;
        }
    }

    for (int i = 0; i < len; i++)
    {
        data[i] = rx_buf[i * 2];
    }

    return BQ76920_I2C_OK;
}

int8_t Bq76920_SingleByteWrite_CRC(uint8_t reg, uint8_t *data)
{

    uint8_t dataBuffer[3] = {BQ76920_ADDRESS << 1, reg, *data};

    SoftI2C_Status i2c_state;

    uint8_t tx_buf[2] = {*data, BQ76920_CRC8(dataBuffer, 3)};

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemWrite(BQ76920_ADDRESS, reg, tx_buf, 2);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    return BQ76920_I2C_OK;
}

int8_t Bq76920_SingleWordWrite_CRC(uint8_t reg, uint8_t *data)
{
    uint8_t dataBuffer[3] = {BQ76920_ADDRESS << 1, reg, *data};

    uint8_t tx_buf[4] = {data[0], BQ76920_CRC8(dataBuffer, 3), data[1], BQ76920_CRC8(&data[1], 1)};

    SoftI2C_Status i2c_state;

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemWrite(BQ76920_ADDRESS, reg, tx_buf, 4);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    return BQ76920_I2C_OK;
}

int8_t Bq76920_BlockWrite_CRC(uint8_t reg, uint8_t *data, uint16_t len)
{
    uint8_t dataBuffer[3] = {BQ76920_ADDRESS << 1, reg, *data};

    uint8_t tx_buf[len * 2];

    SoftI2C_Status i2c_state;

    tx_buf[0] = data[0];
    tx_buf[1] = BQ76920_CRC8(dataBuffer, 3);

    for (int i = 1; i < len; i++)
    {
        tx_buf[i * 2] = data[i];
        tx_buf[i * 2 + 1] = BQ76920_CRC8(&data[i], 1);
    }

    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return BQ76920_MUTE_ERROR;
    }

    i2c_state = SoftI2C_MemWrite(BQ76920_ADDRESS, reg, tx_buf, len * 2);

    xSemaphoreGive(i2c_mute);

    if (i2c_state != SOFT_I2C_OK)
    {
        return i2c_state;
    }

    return BQ76920_I2C_OK;
}

void Bq76920_Init(void)
{
    Bq76920_Sys_Ctrl();

    Bq76920_SetSCDParameter(SCD_DELAY, SCD_THRESHOLE);

    Bq76920_SetOCDParameter(OCD_DELAY, OCD_THRESHOLE);

    Bq76920_Set_OUV_Delay_Parameter(UV_DELAY, OV_DELAY);

    Bq76920_GetADCGain();

    Bq76920_GetADCOffset();

    Bq76920_SetUV_Thres_Parameter(UV_THRESHOLE);

    Bq76920_SetOV_Thres_Parameter(OV_THRESHOLE);
}
/***************************  Monitor  *****************************************/

void Bq76920_UpdataCellVoltage(void)
{
    static uint8_t CellVoltage_Raw[Cell_Num * 2];

    uint8_t Bq76920_state;

    BQ76920_MonitorValidMask &= (uint8_t)~1U;
    Bq76920_state = Bq76920_BlockRead_CRC(VC1_HI, CellVoltage_Raw, Cell_Num * 2);

    if (Bq76920_state != 0)
    {
        Printf("VC faill error num is %d\r\n", Bq76920_state);
        return;
    }

    for (int i = 0; i < Cell_Num; i++)
    {
        BQ76920_MonitorData.CellVoltage[i] =
            ((float)((((uint16_t)CellVoltage_Raw[i * 2] << 8) + CellVoltage_Raw[i * 2 + 1]) *
                         BQ76920_Init.CellVoltage_GAIN / 1000 +
                     BQ76920_Init.CellVoltage_OFFSET) /
             1000);
    }
    BQ76920_MonitorValidMask |= 1U;
}

void Bq76920_UpdataBattteryVoltage(void)
{
    static uint16_t BattteryVoltage_Raw;

    uint8_t Bq76920_state;

    BQ76920_MonitorValidMask &= (uint8_t)~2U;
    Bq76920_state = Bq76920_SingleWordRead_CRC(BAT_HI, &BattteryVoltage_Raw);

    if (Bq76920_state != 0)
    {
        Printf("BAT faill error num is %d\r\n", Bq76920_state);
        return;
    }

    BQ76920_MonitorData.BatteryVoltage =
        ((float)((4 * BattteryVoltage_Raw * BQ76920_Init.CellVoltage_GAIN) / 1000 +
                 BQ76920_Init.CellVoltage_OFFSET * 5)) /
        1000;
    BQ76920_MonitorValidMask |= 2U;
}

void Bq76920_UpdataCellCurrent(void)
{
    static uint16_t CellCurrent_Raw;

    uint8_t Bq76920_state;
    const float cc_lsb_v = 8.44e-6f;
    const float shunt_ohm = 0.005f;

    BQ76920_MonitorValidMask &= (uint8_t)~4U;
    Bq76920_state = Bq76920_SingleWordRead_CRC(CC_HI, &CellCurrent_Raw);

    if (Bq76920_state != 0)
    {
        Printf("CC_HI faill error num is %d\r\n", Bq76920_state);
        return;
    }

    // Bq76920_Sys_Stat_Set(0x80);

    BQ76920_MonitorData.CellCurrent = ((int16_t)CellCurrent_Raw) * cc_lsb_v / shunt_ohm;
    BQ76920_MonitorValidMask |= 4U;
}

void Bq76920_UpdataCellTempturate(void)
{
    static float CellTempturate_Raw = 0.0f;
    static uint16_t VTSX;

    uint8_t Bq76920_state;

    BQ76920_MonitorValidMask &= (uint8_t)~8U;
    Bq76920_state = Bq76920_SingleWordRead_CRC(TS1_HI, &VTSX);

    if (Bq76920_state != 0)
    {
        Printf("TS faill error num is %d\r\n", Bq76920_state);
        return;
    }

    VTSX = VTSX & 0x3FFF;

    CellTempturate_Raw = 0.2f;

    CellTempturate_Raw = (float)VTSX * 382 * 0.000001f;

    CellTempturate_Raw = (10000 * CellTempturate_Raw) / (3.3 - CellTempturate_Raw);

    BQ76920_MonitorData.CellTempturate = NTC_GetTemperature(CellTempturate_Raw);
    BQ76920_MonitorValidMask |= 8U;
}

/***************************  Project  *****************************************/

/* SYS_CTRL2：CHG_ON=bit0、DSG_ON=bit1。整段读改写共用 I2C 锁，
 * 保留 CC_EN 等其他位，避免两任务更新时相互覆盖。返回 0 表示 CRC 和回读均通过。 */
/* 均衡仅由保护任务单一写入，禁止相邻通道，同时最多开启一路。 */
int8_t Bq76920_ReadBalanceMask(uint8_t *mask)
{
    return Bq76920_SingleByteRead_CRC(CELLBAL1, mask) == 0 ? 0 : -1;
}
int8_t Bq76920_SetBalanceMask(uint8_t mask)
{
    uint8_t actual, control, status;
    if ((mask & 0xE0U) || (mask && (mask & (mask - 1U))))
    {
        return -1;
    }
    if (mask)
    {
        if (Bq76920_SingleByteRead_CRC(SYS_CTRL1, &control) != 0 || !(control & 0x10U) ||
            Bq76920_SingleByteRead_CRC(SYS_STAT, &status) != 0 || (status & 0x3FU))
        {
            return -1;
        }
    }
    if (Bq76920_SingleByteWrite_CRC(CELLBAL1, &mask) != 0 ||
        Bq76920_SingleByteRead_CRC(CELLBAL1, &actual) != 0 || actual != mask)
    {
        return -1;
    }
    return 0;
}

int8_t Bq76920_UpdateFets(uint8_t mask, uint8_t enabled)
{
    uint8_t received[2];
    uint8_t crc_input[3] = {BQ76920_ADDRESS << 1, SYS_CTRL2, 0};
    uint8_t sent[2];
    int8_t result = -1;
    if ((mask & ~3U) != 0U || mask == 0U)
    {
        return -1;
    }
    if (xSemaphoreTake(i2c_mute, pdMS_TO_TICKS(50)) != pdTRUE)
    {
        return -1;
    }
    if (SoftI2C_MemRead(BQ76920_ADDRESS, SYS_CTRL2, received, 2) == SOFT_I2C_OK &&
        Bq76920_CRC_Check((0x11U << 8) | received[0], received[1]) == 0)
    {
        sent[0] = (received[0] & (uint8_t)~mask) | (enabled & mask);
        crc_input[2] = sent[0];
        sent[1] = BQ76920_CRC8(crc_input, 3);
        if (SoftI2C_MemWrite(BQ76920_ADDRESS, SYS_CTRL2, sent, 2) == SOFT_I2C_OK &&
            SoftI2C_MemRead(BQ76920_ADDRESS, SYS_CTRL2, received, 2) == SOFT_I2C_OK &&
            Bq76920_CRC_Check((0x11U << 8) | received[0], received[1]) == 0 &&
            (received[0] & mask) == (sent[0] & mask))
        {
            result = 0;
        }
    }
    xSemaphoreGive(i2c_mute);
    return result;
}

int8_t Bq76920_OpenDSG(void)
{
    return Bq76920_UpdateFets(2U, 2U);
}
int8_t Bq76920_CloseDSG(void)
{
    return Bq76920_UpdateFets(2U, 0U);
}
int8_t Bq76920_OpenCHG(void)
{
    return Bq76920_UpdateFets(1U, 1U);
}
int8_t Bq76920_CloseCHG(void)
{
    return Bq76920_UpdateFets(1U, 0U);
}

void Bq76920_SetSCDParameter(uint8_t scd_d, uint8_t scd_t)
{
    uint8_t Bq76920_state;
    uint8_t scd_Parameter = (((scd_d & 0x03) << 3) | (scd_t & 0x07)) & 0x1f;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT1, &scd_Parameter);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_SetOCDParameter(uint8_t ocd_d, uint8_t ocd_t)
{
    uint8_t Bq76920_state;
    uint8_t ocd_Parameter = (((ocd_d & 0x07) << 4) | (ocd_t & 0x0f)) & 0x7f;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT2, &ocd_Parameter);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_SetUV_Thres_Parameter(float uv_t)
{
    uint8_t Bq76920_state;
    float uv_handle;
    uint8_t uv_int8;
    uint16_t uv_adc;

    uv_handle =
        ((uv_t * 1000) - BQ76920_Init.CellVoltage_OFFSET) / BQ76920_Init.CellVoltage_GAIN * 1000;
    uv_adc = (uint16_t)uv_handle;

    /* Extract middle 8 bits */
    uv_int8 = (uint8_t)((uv_adc >> 4) & 0xFFU);

    Bq76920_state = Bq76920_SingleByteWrite_CRC(UV_TRIP, &uv_int8);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_SetOV_Thres_Parameter(float ov_t)
{
    uint8_t Bq76920_state;
    float ov_handle;
    uint8_t ov_int8;
    uint16_t ov_adc;

    ov_handle =
        ((ov_t * 1000) - BQ76920_Init.CellVoltage_OFFSET) / BQ76920_Init.CellVoltage_GAIN * 1000;
    ov_adc = (uint16_t)ov_handle;

    /* Extract middle 8 bits */
    ov_int8 = (uint8_t)((ov_adc >> 4) & 0xFFU);

    Bq76920_state = Bq76920_SingleByteWrite_CRC(OV_TRIP, &ov_int8);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_Set_OUV_Delay_Parameter(uint8_t ov_d, uint8_t uv_d)
{
    uint8_t Bq76920_state;
    uint8_t ouv_d = ((uv_d & 0x03) << 6) | ((ov_d & 0x03) << 4);

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT3, &ouv_d);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_Sys_Ctrl()
{

    uint8_t Bq76920_state;

    uint8_t SYS_CTRL1_Para = 0x18;
    uint8_t SYS_CTRL2_Para = 0x40;
    uint8_t CC_CFG_Para = 0x19;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(SYS_CTRL1, &SYS_CTRL1_Para);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(SYS_CTRL2, &SYS_CTRL2_Para);

    if (Bq76920_state != 0)
    {
        Printf("SYS_CTRL2 faill error num is %d\r\n", Bq76920_state);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(CC_CFG, &CC_CFG_Para);

    if (Bq76920_state != 0)
    {
        Printf("CC_CFG faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_Sys_Stat()
{

    uint8_t Bq76920_state;

    uint8_t SYS_CTRL1_Para = 0x82;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(SYS_STAT, &SYS_CTRL1_Para);

    if (Bq76920_state != 0)
    {
        Printf("SYS_Stat Write faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_Write_System_Status(uint8_t SYS_CTRL1_Para)
{

    uint8_t Bq76920_state;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(SYS_STAT, &SYS_CTRL1_Para);

    if (Bq76920_state != 0)
    {
        Printf("SYS_Stat Write faill error num is %d\r\n", Bq76920_state);
    }
}

void Bq76920_GetADCGain()
{
    uint8_t Bq76920_state;

    uint8_t Bq76920_ADCGAIN1_raw;
    uint8_t Bq76920_ADCGAIN2_raw;

    Bq76920_state = Bq76920_SingleByteRead_CRC(ADCGAIN1, &Bq76920_ADCGAIN1_raw);

    if (Bq76920_state != 0)
    {
        Printf("ADCGAIN1 faill error num is %d\r\n", Bq76920_state);
    }

    Bq76920_state = Bq76920_SingleByteRead_CRC(ADCGAIN2, &Bq76920_ADCGAIN2_raw);

    if (Bq76920_state != 0)
    {
        Printf("ADCGAIN2 faill error num is %d\r\n", Bq76920_state);
    }

    BQ76920_Init.CellVoltage_GAIN = (uint16_t)(365 + (((Bq76920_ADCGAIN1_raw & 0x0c) << 1) |
                                                      ((Bq76920_ADCGAIN2_raw & 0xe0) >> 5)));
}

void Bq76920_GetADCOffset()
{
    uint8_t Bq76920_state;

    uint8_t Bq76920_OFFSET_raw;

    Bq76920_state = Bq76920_SingleByteRead_CRC(ADCOFFSET, &Bq76920_OFFSET_raw);

    BQ76920_Init.CellVoltage_OFFSET = Bq76920_OFFSET_raw;

    if (Bq76920_state != 0)
    {
        Printf("ADCOFFSET faill error num is %d\r\n", Bq76920_state);
    }
}

uint8_t Bq76920_Read_System_Status(void)
{
    uint8_t Bq76920_state;

    uint8_t sys_stat;

    Bq76920_state = Bq76920_SingleByteRead_CRC(SYS_STAT, &sys_stat);

    if (Bq76920_state != 0)
    {
        Printf("SYS_STAT faill error num is %d\r\n", Bq76920_state);
    }

    return sys_stat;
}

uint16_t Bq76920_Read_Fault_Status(void)
{
    uint8_t Bq76920_state;

    uint8_t sys_stat, sys_ctrl;

    Bq76920_state = Bq76920_SingleByteRead_CRC(SYS_STAT, &sys_stat);

    if (Bq76920_state != 0)
    {
        Printf("SYS_STAT faill error num is %d\r\n", Bq76920_state);
    }

    Bq76920_state = Bq76920_SingleByteRead_CRC(SYS_CTRL2, &sys_ctrl);

    if (Bq76920_state != 0)
    {
        Printf("SYS_STAT faill error num is %d\r\n", Bq76920_state);
    }

    return ((uint16_t)(sys_stat << 8) | sys_ctrl);
}
/*
void Bq76920_SetParameter()
{
        uint8_t Bq76920_state;
    char    rx_buf[64];

        uint8_t PROTECT1_para;
        uint8_t PROTECT2_para;
        uint8_t PROTECT3_para;
        uint8_t OV_TRIP_para;
        uint8_t UV_TRIP_para;

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT1, &PROTECT1_para);

    if(Bq76920_state != 0)
    {
        sprintf(rx_buf, "SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
        HAL_UART_Transmit(&huart1, (uint8_t*)rx_buf, strlen(rx_buf), 100);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT2, &PROTECT2_para);

    if(Bq76920_state != 0)
    {
        sprintf(rx_buf, "SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
        HAL_UART_Transmit(&huart1, (uint8_t*)rx_buf, strlen(rx_buf), 100);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(PROTECT3, &PROTECT3_para);

    if(Bq76920_state != 0)
    {
        sprintf(rx_buf, "SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
        HAL_UART_Transmit(&huart1, (uint8_t*)rx_buf, strlen(rx_buf), 100);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(OV_TRIP, &OV_TRIP_para);

    if(Bq76920_state != 0)
    {
        sprintf(rx_buf, "SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
        HAL_UART_Transmit(&huart1, (uint8_t*)rx_buf, strlen(rx_buf), 100);
    }

    Bq76920_state = Bq76920_SingleByteWrite_CRC(UV_TRIP, &UV_TRIP_para);

    if(Bq76920_state != 0)
    {
        sprintf(rx_buf, "SYS_CTRL1 faill error num is %d\r\n", Bq76920_state);
        HAL_UART_Transmit(&huart1, (uint8_t*)rx_buf, strlen(rx_buf), 100);
    }
}
*/
