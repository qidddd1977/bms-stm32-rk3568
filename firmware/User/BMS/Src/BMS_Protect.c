#include "BMS_Protect.h"
#include "BMS_Analysis.h"
#include "BMS_Balance.h"
#include "BMS_Communication.h"
#include "BMS_Control.h"
#include "BMS_Monitor.h"
#include "drv_soft_bq76920.h"

#include "main.h"

#include "FreeRTOS.h"
#include "timers.h"
BMS_Fault_t bms_fault_status;
BMS_SoftCheck_t bms_softcheck_status;

int8_t Bms_HalProtectStandby()
{
    Bq76920_CloseDSG();
    Bq76920_CloseCHG();

    return 0;
}

int8_t Bms_HalProtectCharge()
{
    if ((bms_fault_status & BMS_FAULT_CELL_OV) || (bms_fault_status & BMS_FAULT_CHG_OC) ||
        (bms_fault_status & BMS_FAULT_CHG_OT) || (bms_fault_status & BMS_FAULT_CHG_UT) ||
        (bms_fault_status & BMS_FAULT_AFE))
    {
        Printf("OpenCHG Fail\r\n");
        return -1;
    }

    if (Bq76920_OpenCHG() == -1)
    {
        Printf("OpenCHG Fail\r\n");
        return -1;
    }

    return 0;
}

int8_t Bms_HalProtectDisCharge()
{
    if ((bms_fault_status & BMS_FAULT_CELL_UV) || (bms_fault_status & BMS_FAULT_DISCHG_OC) ||
        (bms_fault_status & BMS_FAULT_SHORT) || (bms_fault_status & BMS_FAULT_DISCHG_OT) ||
        (bms_fault_status & BMS_FAULT_DISCHG_UT) || (bms_fault_status & BMS_FAULT_AFE))
    {
        Printf("OpenDHG Fail\r\n");
        return -1;
    }

    if (Bq76920_OpenDSG() == -1)
    {
        Printf("OpenDHG Fail\r\n");
        return -1;
    }

    return 0;
}

int8_t Bms_HalProtectFault()
{
    uint8_t sys_stat;

    if (Bq76920_SingleByteRead_CRC(SYS_STAT, &sys_stat) != 0)
    {
        sys_stat = 0U;
        bms_fault_status |= BMS_FAULT_I2C;
    }
    if (Bq76920_UpdateFets(3U, 0U) != 0)
    {
        bms_fault_status |= BMS_FAULT_I2C;
    }

    BMS_BalanceEmergencyStop(BMS_BALANCE_FAULT);

    if ((sys_stat & (1U << 0)) || (bms_softcheck_status & BMS_SoftCheck_DISCHG_OC))
    {
        bms_fault_status |= BMS_FAULT_DISCHG_OC;
        Printf("FAULT: Discharge overcurrent (OCD)\r\n");
    }

    if ((sys_stat & (1U << 1)) || (bms_softcheck_status & BMS_SoftCheck_SHORT))
    {
        bms_fault_status |= BMS_FAULT_SHORT;
        Printf("FAULT: Discharge short circuit (SCD)\r\n");
    }

    if ((sys_stat & (1U << 2)) || (bms_softcheck_status & BMS_SoftCheck_CELL_OV))
    {
        bms_fault_status |= BMS_FAULT_CELL_OV;
        Printf("FAULT: Cell overvoltage (OV)\r\n");
    }

    if ((sys_stat & (1U << 3)) || (bms_softcheck_status & BMS_SoftCheck_CELL_UV))
    {
        bms_fault_status |= BMS_FAULT_CELL_UV;
        Printf("FAULT: Cell undervoltage (UV)\r\n");
    }

    if (sys_stat & (1U << 4))
    {
        bms_fault_status |= BMS_FAULT_AFE;
        Printf("FAULT: External ALERT override (OVRD_ALERT)\r\n");
    }

    if (sys_stat & (1U << 5))
    {
        bms_fault_status |= BMS_FAULT_AFE;
        Printf("FAULT: AFE internal fault (DEVICE_XREADY)\r\n");
    }

    if (bms_softcheck_status & BMS_SoftCheck_CHG_OT)
    {
        bms_fault_status |= BMS_FAULT_CHG_OT;
        Printf("FAULT: Charge overtemperature (CHG_OT)\r\n");
    }

    if (bms_softcheck_status & BMS_SoftCheck_CHG_UT)
    {
        bms_fault_status |= BMS_FAULT_CHG_UT;
        Printf("FAULT: Charge undertemperature (CHG_UT)\r\n");
    }

    if (bms_softcheck_status & BMS_SoftCheck_DISCHG_UT)
    {
        bms_fault_status |= BMS_FAULT_DISCHG_UT;
        Printf("FAULT: Discharge undertemperature (DISCHG_UT)\r\n");
    }

    if (bms_softcheck_status & BMS_SoftCheck_DISCHG_OT)
    {
        bms_fault_status |= BMS_FAULT_DISCHG_OT;
        Printf("FAULT: Discharge overtemperature (DISCHG_OT)\r\n");
    }

    if (bms_softcheck_status & BMS_SoftCheck_CHG_OC)
    {
        bms_fault_status |= BMS_FAULT_CHG_OC;
        Printf("FAULT: Charge overcurrent (CHG_OC)\r\n");
    }

    if (BMS_ControlAutomaticEnabled() && xTimerStart(fault_timer, 0) != pdPASS)
    {
        Printf("ERROR: Fault recovery timer start command failed\r\n");
    }

    return 0;
}

/* 写 1 清除对应硬件故障后必须回读；读取失败或故障仍在时不清软件锁存。 */
static uint8_t clear_hardware_fault(uint8_t mask)
{
    uint8_t actual;
    return Bq76920_SingleByteWrite_CRC(SYS_STAT, &mask) == 0 &&
           Bq76920_SingleByteRead_CRC(SYS_STAT, &actual) == 0 && (actual & mask) == 0U;
}

int8_t Bms_HalProtectRecovery(void)
{
    BMS_RecoveryConfig config;
    Bms_MonitorDataTypedef sample;
    uint8_t index, overvoltage_ok = 1U, undervoltage_ok = 1U;
    uint8_t hardware;
    if (!BMS_CanCopyMonitor(&sample))
    {
        return -1;
    }
    BMS_ControlGetConfig(&config);
    for (index = 0U; index < 5U; ++index)
    {
        if (!(sample.CellVoltage[index] < config.overvoltage_mv / 1000.0f))
        {
            overvoltage_ok = 0U;
        }
        if (!(sample.CellVoltage[index] > config.undervoltage_mv / 1000.0f))
        {
            undervoltage_ok = 0U;
        }
    }
    if ((bms_fault_status & BMS_FAULT_CELL_OV) && overvoltage_ok &&
        clear_hardware_fault(BQ76920_CLEAR_OV))
    {
        bms_fault_status &= ~BMS_FAULT_CELL_OV;
        bms_softcheck_status &= ~BMS_SoftCheck_CELL_OV;
    }
    if ((bms_fault_status & BMS_FAULT_CELL_UV) && undervoltage_ok &&
        clear_hardware_fault(BQ76920_CLEAR_UV))
    {
        bms_fault_status &= ~BMS_FAULT_CELL_UV;
        bms_softcheck_status &= ~BMS_SoftCheck_CELL_UV;
    }
    if (sample.CellCurrent > config.discharge_current_ma / 1000.0f)
    {
        if ((bms_fault_status & BMS_FAULT_DISCHG_OC) && clear_hardware_fault(BQ76920_CLEAR_OCD))
        {
            bms_fault_status &= ~BMS_FAULT_DISCHG_OC;
            bms_softcheck_status &= ~BMS_SoftCheck_DISCHG_OC;
        }
        if ((bms_fault_status & BMS_FAULT_SHORT) && clear_hardware_fault(BQ76920_CLEAR_SCD))
        {
            bms_fault_status &= ~BMS_FAULT_SHORT;
            bms_softcheck_status &= ~BMS_SoftCheck_SHORT;
        }
    }
    if (sample.CellCurrent < config.charge_current_ma / 1000.0f)
    {
        bms_fault_status &= ~BMS_FAULT_CHG_OC;
        bms_softcheck_status &= ~BMS_SoftCheck_CHG_OC;
    }
    if (sample.CellTempturate > config.charge_min_deci_c / 10.0f &&
        sample.CellTempturate < config.charge_max_deci_c / 10.0f)
    {
        bms_fault_status &= ~(BMS_FAULT_CHG_OT | BMS_FAULT_CHG_UT);
        bms_softcheck_status &= ~(BMS_SoftCheck_CHG_OT | BMS_SoftCheck_CHG_UT);
    }
    if (sample.CellTempturate > config.discharge_min_deci_c / 10.0f &&
        sample.CellTempturate < config.discharge_max_deci_c / 10.0f)
    {
        bms_fault_status &= ~(BMS_FAULT_DISCHG_OT | BMS_FAULT_DISCHG_UT);
        bms_softcheck_status &= ~(BMS_SoftCheck_DISCHG_OT | BMS_SoftCheck_DISCHG_UT);
    }
    /* 未实现的 I2C/NTC/AFE/SENSOR 故障保持锁存，禁止远程强制清除。 */
    if (bms_fault_status != 0 || bms_softcheck_status != 0 ||
        Bq76920_SingleByteRead_CRC(SYS_STAT, &hardware) != 0 || (hardware & 0x3FU) != 0U)
    {
        return -1;
    }
    (void)xTimerStop(fault_timer, 0);
    return 0;
}

int8_t Bms_HalProtectSleep()
{

    return 0;
}

BMS_SoftCheck_t BMS_HalStandbySafetyCheck()
{
    // BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    if (Bms_AnalysisData.CellVoltage_Min < UV_THRESHOLE)
    {
        bms_softcheck_status |= BMS_SoftCheck_CELL_UV;

        Bq76920_CloseDSG();
    }
    if (Bms_AnalysisData.CellVoltage_Max > OV_THRESHOLE)
    {
        bms_softcheck_status |= BMS_SoftCheck_CELL_OV;

        Bq76920_CloseCHG();
    }
    if (Bms_MonitorData.CellTempturate > BMS_CHG_OT_RECOVERY)
    {
        bms_softcheck_status |= BMS_FAULT_CHG_OT;

        Bq76920_CloseCHG();
    }
    if (Bms_MonitorData.CellTempturate < BMS_CHG_UT_RECOVERY)
    {
        bms_softcheck_status |= BMS_FAULT_CHG_UT;

        Bq76920_CloseCHG();
    }
    if (Bms_MonitorData.CellTempturate > BMS_DISCHG_OT_RECOVERY)
    {
        bms_softcheck_status |= BMS_FAULT_DISCHG_OT;

        Bq76920_CloseDSG();
    }
    if (Bms_MonitorData.CellTempturate < BMS_DISCHG_UT_RECOVERY)
    {
        bms_softcheck_status |= BMS_FAULT_DISCHG_UT;

        Bq76920_CloseDSG();
    }

    return bms_softcheck_status;
}

BMS_SoftCheck_t BMS_HalChargeSafetyCheck(void)
{
    //	BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    if (Bms_AnalysisData.CellVoltage_Min < UV_THRESHOLE)
    {
        Bq76920_CloseDSG();

        bms_softcheck_status |= BMS_SoftCheck_CELL_UV;
    }
    if (Bms_AnalysisData.CellVoltage_Max > OV_THRESHOLE)
    {
        Bq76920_CloseCHG();

        bms_softcheck_status |= BMS_SoftCheck_CELL_OV;
    }
    if (Bms_MonitorData.CellTempturate > BMS_CHG_OT_RECOVERY)
    {
        Bq76920_CloseCHG();

        bms_softcheck_status |= BMS_FAULT_CHG_OT;
    }
    if (Bms_MonitorData.CellTempturate < BMS_CHG_UT_RECOVERY)
    {
        Bq76920_CloseCHG();

        bms_softcheck_status |= BMS_FAULT_CHG_UT;
    }

    return bms_softcheck_status;
}

BMS_SoftCheck_t BMS_HalDisChargeSafetyCheck(void)
{
    // BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    if (Bms_AnalysisData.CellVoltage_Min < UV_THRESHOLE)
    {
        Bq76920_CloseDSG();

        bms_softcheck_status |= BMS_SoftCheck_CELL_UV;
    }
    if (Bms_AnalysisData.CellVoltage_Max > OV_THRESHOLE)
    {
        Bq76920_CloseCHG();

        bms_softcheck_status |= BMS_SoftCheck_CELL_OV;
    }
    if (Bms_MonitorData.CellTempturate > BMS_DISCHG_OT_RECOVERY)
    {
        Bq76920_CloseDSG();

        bms_softcheck_status |= BMS_FAULT_DISCHG_OT;
    }
    if (Bms_MonitorData.CellTempturate < BMS_DISCHG_UT_RECOVERY)
    {
        Bq76920_CloseDSG();

        bms_softcheck_status |= BMS_FAULT_DISCHG_UT;
    }

    return bms_softcheck_status;
}

BMS_SoftCheck_t BMS_HalFaultSafetyCheck(void)
{
    BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    return BMS_SoftCheck;
}

BMS_SoftCheck_t BMS_HalRecoverySafetyCheck(void)
{
    BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    return BMS_SoftCheck;
}

BMS_SoftCheck_t BMS_HalSleepSafetyCheck(void)
{
    BMS_SoftCheck_t BMS_SoftCheck = BMS_SoftCheck_NONE;

    return BMS_SoftCheck;
}
