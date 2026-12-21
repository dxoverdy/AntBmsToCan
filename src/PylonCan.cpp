/*
PylonCan.cpp

See PylonCan.h

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "PylonCan.h"

#include <string.h>

namespace PylonCan
{

namespace
{

void putU16(uint8_t* data, size_t i, uint16_t value)
{
    data[i] = (uint8_t)(value & 0xFF);
    data[i + 1] = (uint8_t)((value >> 8) & 0xFF);
}

void putS16(uint8_t* data, size_t i, int16_t value)
{
    putU16(data, i, (uint16_t)value);
}

int16_t clampS16(int32_t value)
{
    if (value > INT16_MAX) return INT16_MAX;
    if (value < INT16_MIN) return INT16_MIN;
    return (int16_t)value;
}

uint16_t clampU16(int32_t value)
{
    if (value > UINT16_MAX) return UINT16_MAX;
    if (value < 0) return 0;
    return (uint16_t)value;
}

Frame makeFrame(uint32_t id, uint8_t len)
{
    Frame frame;
    frame.id = id;
    frame.len = len;
    memset(frame.data, 0, sizeof(frame.data));
    return frame;
}

} // namespace


int16_t batteryTemperatureDeciCelsius(const AntBms::Status& status, Profile profile)
{
    int16_t celsius = status.temperatures[AntBms::TEMPERATURE_MOSFET];

    if (profile == Profile::PylonSpec)
    {
        // Hottest connected cell sensor, falling back to the MOSFET if no cell sensor is connected
        bool found = false;
        int16_t hottest = 0;
        for (size_t i = AntBms::TEMPERATURE_SENSOR_1; i <= AntBms::TEMPERATURE_SENSOR_4; i++)
        {
            const int16_t t = status.temperatures[i];
            if (t <= AntBms::TEMPERATURE_NOT_CONNECTED)
            {
                continue;
            }
            if (!found || t > hottest)
            {
                hottest = t;
                found = true;
            }
        }
        if (found)
        {
            celsius = hottest;
        }
    }

    return clampS16((int32_t)celsius * 10);
}


int16_t batteryCurrentDeciAmps(const AntBms::Status& status, const Settings& settings)
{
    const int32_t current = settings.antCurrentPositiveIsCharge ? status.currentDeciAmps : -status.currentDeciAmps;
    return clampS16(current);
}


size_t buildFrames(const AntBms::Status& status, const Settings& settings, Frame out[FRAME_COUNT])
{
    const bool spec = settings.profile == Profile::PylonSpec;
    size_t n = 0;

    // 0x351 - Limits
    // 0-1 Charge voltage limit      u16 0.1 V
    // 2-3 Charge current limit      s16 0.1 A
    // 4-5 Discharge current limit   s16 0.1 A
    // 6-7 Discharge voltage limit   u16 0.1 V  (Not in the Pylontech document, Victron/SMA convention.  Harmless.)
    {
        Frame f = makeFrame(ID_LIMITS, 8);
        // e.g. 2618 mV * 22 cells = 57596 mV / 100 = 575 (57.5 V). Truncates, as it always has.
        putU16(f.data, 0, clampU16(((int32_t)settings.chargeVoltageLimitPerCellMillivolts * settings.cellCount) / 100));
        putS16(f.data, 2, settings.chargeCurrentLimitDeciAmps);
        putS16(f.data, 4, settings.dischargeCurrentLimitDeciAmps);
        putU16(f.data, 6, clampU16(((int32_t)settings.dischargeVoltageLimitPerCellMillivolts * settings.cellCount) / 100));
        out[n++] = f;
    }

    // 0x355 - State of charge / health
    // 0-1 SOC                       u16 1 %
    // 2-3 SOH                       u16 1 %
    // 4-5 SOC * 10                  (Not in the Pylontech document.  Kept for LEGACY compatibility.)
    {
        Frame f = makeFrame(ID_SOC_SOH, 8);
        putU16(f.data, 0, status.soc);
        putU16(f.data, 2, settings.stateOfHealthPercent);
        putU16(f.data, 4, (uint16_t)(status.soc * 10));
        out[n++] = f;
    }

    // 0x356 - Voltage / current / temperature
    // 0-1 Battery voltage           s16 0.01 V
    // 2-3 Battery current           s16 0.1 A   (positive = charging)
    // 4-5 Battery temperature       s16 0.1 C
    {
        Frame f = makeFrame(ID_VOLTAGE_CURRENT_TEMP, spec ? 6 : 8);
        putU16(f.data, 0, clampU16((int32_t)status.totalVoltageDeciVolts * 10));
        putS16(f.data, 2, batteryCurrentDeciAmps(status, settings));
        putS16(f.data, 4, batteryTemperatureDeciCelsius(status, settings.profile));
        out[n++] = f;
    }

    // 0x359 - Protection and alarm flags
    // 0-1 Protection flags, 2-3 Alarm flags (all clear for now)
    // 4   Pack count
    // 5-6 'P', 'N'
    {
        Frame f = makeFrame(ID_PROTECTION_ALARMS, spec ? 7 : 8);
        if (spec)
        {
            f.data[4] = 1;
            f.data[5] = 'P';
            f.data[6] = 'N';
        }
        out[n++] = f;
    }

    // 0x35C - Request flags
    // 0   Bit 7 charge enable, bit 6 discharge enable, bit 5 request force charge
    {
        Frame f = makeFrame(ID_REQUEST_FLAGS, spec ? 2 : 8);
        if (spec)
        {
            if (settings.chargeDischargeEnableFromBms)
            {
                if (status.chargeMosfetStatus == AntBms::MOSFET_STATUS_ON) f.data[0] |= 0x80;
                if (status.dischargeMosfetStatus == AntBms::MOSFET_STATUS_ON) f.data[0] |= 0x40;
            }
            else
            {
                f.data[0] = 0xC0;
            }
        }
        out[n++] = f;
    }

    // 0x35E - Manufacturer name, ASCII
    {
        static const char legacyName[8] = { 'P', 'Y', 'L', 'O', 'Y', 'L', 'O', 'N' };
        static const char specName[8] = { 'P', 'Y', 'L', 'O', 'N', ' ', ' ', ' ' };
        Frame f = makeFrame(ID_MANUFACTURER, 8);
        memcpy(f.data, spec ? specName : legacyName, 8);
        out[n++] = f;
    }

    return n;
}


const char* profileName(Profile profile)
{
    return profile == Profile::PylonSpec ? "PYLON_SPEC" : "LEGACY";
}

} // namespace PylonCan
