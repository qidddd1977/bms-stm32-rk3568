#ifndef __DRV_SOFT_BQ76920_H
#define __DRV_SOFT_BQ76920_H

#include <stdint.h>

/* 最近一轮采样成功位：单体、总压、电流、温度。失败时不能沿用旧值冒充新采样。 */
extern uint8_t BQ76920_MonitorValidMask;

#include "FreeRTOS.h"
#include "semphr.h"

typedef struct
{
	uint16_t CellVoltage_GAIN;
	int8_t CellVoltage_OFFSET;

}BQ76920_InitTypedef;


typedef struct
{
	float CellVoltage[5];
	float BatteryVoltage;
	float CellTempturate;
	float CellCurrent;

}BQ76920_MonitorDataTypedef;

typedef enum
{
    BQ76920_I2C_OK = 0,
    BQ76920_I2C_NACK = 1,
    BQ76920_I2C_TIMEOUT = 2,
    BQ76920_I2C_BUSY = 3,
    BQ76920_I2C_PARAM_ERROR = 4,
    BQ76920_I2C_ADD_ERROR = 5,
		BQ76920_I2C_REG_ERROR = 6,
	  BQ76920_CRC_ERROR = 7,
		BQ76920_MUTE_ERROR = 8
} BQ76920_Status;


#define SCD_DELAY      0X03
#define SCD_THRESHOLE  0X01
#define OCD_DELAY      0X03
#define OCD_THRESHOLE  0X02
#define UV_DELAY       0X00
#define OV_DELAY       0X00

#define UV_THRESHOLE   3
#define OV_THRESHOLE   4.0
#define UV_THRESHOLE_RECOVERY   3.1
#define OV_THRESHOLE_RECOVERY   3.9
#define CURRENT_DISCHARGE_RECOVERY -3
#define CURRENT_CHARGE_RECOVERY 3
#define BMS_CHG_UT_RECOVERY 0
#define BMS_CHG_OT_RECOVERY 45
#define BMS_DISCHG_UT_RECOVERY 0
#define BMS_DISCHG_OT_RECOVERY 50

#define BQ76920_ADDRESS 0x08

#define CELLBAL1 0x01U
#define SYS_STAT  0X00
#define CC_CFG    0x0b
#define SYS_CTRL1 0x04
#define SYS_CTRL2 0x05

#define ADCGAIN1  0x50
#define ADCOFFSET 0x51
#define ADCGAIN2  0x59

#define PROTECT1  0x06
#define PROTECT2  0x07
#define PROTECT3  0x08
#define OV_TRIP   0x09
#define UV_TRIP   0x0A

#define Cell_Num 5
/*****************************CELL VOLTAGE REGISTERS***********************************/

#define VC1_HI 0x0C
#define VC1_LO 0x0D
#define VC2_HI 0x0E
#define VC2_LO 0x0F
#define VC3_HI 0x10
#define VC3_LO 0x11
#define VC4_HI 0x12
#define VC4_LO 0x13
#define VC5_HI 0x14
#define VC5_LO 0x15
/*****************************BATTERY VOLTAGE REGISTERS***********************************/
#define BAT_HI 0x2A
#define BAT_LO 0x2B

/*****************************EXTERN TEMP REGISTERS***********************************/

#define TS1_HI 0x2C
#define TS1_LO 0x2D

/*****************************CC REGISTERS***********************************/
#define CC_HI  0x32
#define CC_LO  0x33

#define BQ76920_CLEAR_UV   0x08U  
#define BQ76920_CLEAR_OV   0x04U  
#define BQ76920_CLEAR_SCD  0x02U  
#define BQ76920_CLEAR_OCD  0x01U  

void Bq76920_Init(void);
void Bq76920_UpdataCellVoltage(void);
void Bq76920_UpdataBattteryVoltage(void);
void Bq76920_UpdataCellCurrent(void);
void Bq76920_UpdataCellTempturate(void);

int8_t Bq76920_SetBalanceMask(uint8_t mask);
int8_t Bq76920_ReadBalanceMask(uint8_t *mask);
int8_t Bq76920_UpdateFets(uint8_t mask, uint8_t enabled);
int8_t Bq76920_SingleByteRead_CRC(uint8_t reg, uint8_t *data);
int8_t Bq76920_SingleByteWrite_CRC(uint8_t reg, uint8_t *data);
int8_t Bq76920_OpenDSG(void);
int8_t Bq76920_CloseDSG(void);
int8_t Bq76920_OpenCHG(void);
int8_t Bq76920_CloseCHG(void);

void Bq76920_SetSCDParameter(uint8_t scd_d,uint8_t scd_t);
void Bq76920_SetOCDParameter(uint8_t ocd_d,uint8_t ocd_t);
void Bq76920_SetUV_Thres_Parameter(float uv_t);
void Bq76920_SetOV_Thres_Parameter(float ov_t);
void Bq76920_Set_OUV_Delay_Parameter(uint8_t ov_d,uint8_t uv_d);
void Bq76920_Sys_Ctrl(void);
void Bq76920_GetADCGain(void);
void Bq76920_GetADCOffset(void);
void Bq76920_Sys_Stat(void);
	
uint8_t Bq76920_Read_System_Status(void);
uint16_t Bq76920_Read_Fault_Status(void);
void Bq76920_Write_System_Status(uint8_t SYS_CTRL1_Para);

extern BQ76920_MonitorDataTypedef BQ76920_MonitorData;
extern SemaphoreHandle_t i2c_mute;
#endif
