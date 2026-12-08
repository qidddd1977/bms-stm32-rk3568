#include "BMS_APP.h"

#include "drv_soft_bq76920.h"

uint8_t BMS_Read_System_Status()
{

		return  Bq76920_Read_System_Status();

}

void BMS_Write_System_Status(uint8_t SYS_CTRL1_Para)
{

		Bq76920_Write_System_Status(SYS_CTRL1_Para);
	
}

uint16_t BMS_Read_Fault_Status()
{
	
		return  Bq76920_Read_Fault_Status();
			
}
