#ifndef __BMS_Monitor_H
#define __BMS_Monitor_H

#define Cell_Num 5

void Bms_HalMonitorCellVoltage(void);
void Bms_HalMonitorBattteryVoltage(void);
void Bms_HalMonitorCellCurrent(void);
void Bms_HalMonitorCellTempturate(void);
void Bms_HalMonitorCellException(void);

typedef struct
{
	float CellVoltage[5];
	float BatteryVoltage;
	float CellTempturate;
	float CellCurrent;

}Bms_MonitorDataTypedef;

extern Bms_MonitorDataTypedef Bms_MonitorData;
#endif
