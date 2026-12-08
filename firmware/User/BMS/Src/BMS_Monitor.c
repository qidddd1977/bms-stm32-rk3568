#include "BMS_Monitor.h"

#include "drv_soft_bq76920.h"

Bms_MonitorDataTypedef Bms_MonitorData;

//Monitor Cell Voltage
void Bms_HalMonitorCellVoltage(void)
{
		Bq76920_UpdataCellVoltage();
		
		for(int i = 0;i < Cell_Num;i ++)
		{
				Bms_MonitorData.CellVoltage[i] = BQ76920_MonitorData.CellVoltage[i];
		}
}

//Monitor Batttery Voltage
void Bms_HalMonitorBattteryVoltage(void)
{
		Bq76920_UpdataBattteryVoltage();
	
		Bms_MonitorData.BatteryVoltage = BQ76920_MonitorData.BatteryVoltage;

}


//Monitor Batttery Current
void Bms_HalMonitorCellCurrent(void)
{
		Bq76920_UpdataCellCurrent();
		
		Bms_MonitorData.CellCurrent = BQ76920_MonitorData.CellCurrent;
}


//Monitor Cell Tempturate
void Bms_HalMonitorCellTempturate(void)
{
		Bq76920_UpdataCellTempturate();

		Bms_MonitorData.CellTempturate = BQ76920_MonitorData.CellTempturate;
}
