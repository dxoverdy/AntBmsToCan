/*
LithiumCan.cpp

See LithiumCan.h.  The decodes quoted below are what the inverters' firmware does with each byte:
"SOFAR" = ME3000SP v3.40 General Lithium handler (docs/03-general-lithium-protocol.md),
"SMILE5" = AlphaESS SMILE5 EMS (docs/08-smile5-ems-bms-protocol.md).

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "LithiumCan.h"

#include <string.h>

namespace LithiumCan
{

namespace
{

void putBe16(uint8_t* data, size_t i, uint16_t value)
{
    data[i] = (uint8_t)((value >> 8) & 0xFF);
    data[i + 1] = (uint8_t)(value & 0xFF);
}

uint16_t clampU16(int32_t value)
{
    if (value > UINT16_MAX) return UINT16_MAX;
    if (value < 0) return 0;
    return (uint16_t)value;
}

uint8_t clampU8(int32_t value)
{
    if (value > UINT8_MAX) return UINT8_MAX;
    if (value < 0) return 0;
    return (uint8_t)value;
}

CanFrame makeFrame(uint32_t id)
{
    CanFrame frame;
    frame.id = id;
    frame.extended = true;
    frame.len = 8;
    memset(frame.data, 0, sizeof(frame.data));
    return frame;
}

/*
Watts to send so that the inverter's own sum,
    current (0.01 A) = watts * 1000 / CAPREF     (SOFAR, CAPREF = pack voltage in 0.1 V)
comes out at the wanted current limit.  Rounded down, so the inverter never gets more than the limit.
*/
uint16_t limitWatts(int16_t limitDeciAmps, uint16_t packDeciVolts)
{
    if (limitDeciAmps <= 0)
    {
        return 0;
    }
    return clampU16(((int32_t)limitDeciAmps * packDeciVolts) / 100);
}

struct Extreme
{
    int16_t value;
    uint8_t number;     // 1-based sensor / cell number
};

// Lowest and highest of the connected cell temperature sensors (falling back to the MOSFET sensor)
void temperatureExtremes(const AntBms::Status& status, Extreme& low, Extreme& high)
{
    bool found = false;
    for (size_t i = AntBms::TEMPERATURE_SENSOR_1; i <= AntBms::TEMPERATURE_SENSOR_4; i++)
    {
        const int16_t t = status.temperatures[i];
        if (t <= AntBms::TEMPERATURE_NOT_CONNECTED)
        {
            continue;
        }
        const uint8_t number = (uint8_t)(i - AntBms::TEMPERATURE_SENSOR_1 + 1);
        if (!found || t < low.value) low = { t, number };
        if (!found || t > high.value) high = { t, number };
        found = true;
    }
    if (!found)
    {
        low = { status.temperatures[AntBms::TEMPERATURE_MOSFET], 0 };
        high = low;
    }
}

} // namespace


int16_t batteryCurrentDeciAmps(const AntBms::Status& status, const Settings& settings)
{
    const int32_t current = settings.antCurrentPositiveIsCharge ? status.currentDeciAmps : -status.currentDeciAmps;
    if (current > INT16_MAX) return INT16_MAX;
    if (current < INT16_MIN) return INT16_MIN;
    return (int16_t)current;
}


uint8_t socCounts(uint8_t socPercent)
{
    // 0.4 % per count, rounded: 100 % -> 250
    const uint32_t counts = ((uint32_t)socPercent * 5 + 1) / 2;
    return counts > 250 ? 250 : (uint8_t)counts;
}


uint8_t moduleCount(const AntBms::Status& status, const Settings& settings)
{
    const uint8_t most = settings.variant == Variant::Smile5 ? SMILE5_MAX_MODULES : 16;
    if (settings.modules > 0)
    {
        return settings.modules > most ? most : settings.modules;
    }
    // Capacity setting from the BMS (0.000001 Ah), rounded to whole 56 Ah modules
    const uint32_t ampHours = status.totalCapacityMicroAmpHours / 1000000UL;
    const uint32_t modules = (ampHours + MODULE_AMP_HOURS / 2) / MODULE_AMP_HOURS;
    return modules < 1 ? 1 : (modules > most ? most : (uint8_t)modules);
}


// The inverter's own charge voltage is 54.0 V for these type codes (57.6 V for the rest)
static bool in54VoltGroup(Variant variant, uint8_t typeCode)
{
    if (typeCode == 3 || typeCode == 13) return true;
    return variant == Variant::Smile5 && (typeCode == 30 || typeCode == 33 || typeCode == 35);
}


size_t buildFrames(const AntBms::Status& status, const Settings& settings, Guard& guard,
                   CanFrame out[MAX_FRAMES], Summary* summary)
{
    const bool smile5 = settings.variant == Variant::Smile5;
    const uint16_t packDeciVolts = status.totalVoltageDeciVolts;
    const uint8_t modules = moduleCount(status, settings);
    size_t n = 0;

    // Voltage backstops.  Who does what: the BMS protects the cells (its MOSFETs); the inverter is the
    // charger - it charges up to its own fixed voltage (57.6 V, or 54.0 V for type codes 3 and 13) and
    // holds it, which is the taper as the pack fills, and stops discharging at its own floor.  These
    // inverters can't be told a different voltage, so AntBmsToCan only steps in when the CVL / DVL
    // settings are tighter than the inverter's own: then it takes away permission to charge /
    // discharge at that voltage, with hysteresis.  When they match (22 x 2.618 V = 57.6 V), it stays
    // out of the way and lets the inverter finish its taper.
    const uint32_t cvlPackMv = (uint32_t)settings.chargeVoltageLimitPerCellMillivolts * settings.cellCount;
    const uint32_t dvlPackMv = (uint32_t)settings.dischargeVoltageLimitPerCellMillivolts * settings.cellCount;
    const bool group54V = in54VoltGroup(settings.variant, settings.batteryTypeCode);
    const uint32_t inverterChargeMv = group54V ? INVERTER_CHARGE_MV_54V_GROUP : INVERTER_CHARGE_MV;
    const uint32_t inverterFloorMv = !smile5 ? SOFAR_DISCHARGE_FLOOR_MV
                                   : (group54V ? SMILE5_DISCHARGE_FLOOR_MV_54V_GROUP : SMILE5_DISCHARGE_FLOOR_MV);
    const bool chargeBackstop = cvlPackMv + BACKSTOP_MARGIN_MV < inverterChargeMv;
    const bool dischargeBackstop = dvlPackMv > inverterFloorMv + BACKSTOP_MARGIN_MV;
    const uint32_t packMv = (uint32_t)packDeciVolts * 100;
    const uint32_t hysteresisMv = (uint32_t)CUTOFF_HYSTERESIS_DECIVOLTS * 100;
    if (!chargeBackstop) guard.chargeStopped = false;
    else if (!guard.chargeStopped && packMv >= cvlPackMv) guard.chargeStopped = true;
    else if (guard.chargeStopped && packMv + hysteresisMv <= cvlPackMv) guard.chargeStopped = false;
    if (!dischargeBackstop) guard.dischargeStopped = false;
    else if (!guard.dischargeStopped && packMv <= dvlPackMv) guard.dischargeStopped = true;
    else if (guard.dischargeStopped && packMv >= dvlPackMv + hysteresisMv) guard.dischargeStopped = false;

    bool chargeAllowed = !guard.chargeStopped && settings.chargeCurrentLimitDeciAmps > 0;
    bool dischargeAllowed = !guard.dischargeStopped && settings.dischargeCurrentLimitDeciAmps > 0;
    if (settings.chargeDischargeEnableFromBms)
    {
        chargeAllowed = chargeAllowed && status.chargeMosfetStatus == AntBms::MOSFET_STATUS_ON;
        dischargeAllowed = dischargeAllowed && status.dischargeMosfetStatus == AntBms::MOSFET_STATUS_ON;
    }
    if (settings.withdraw)
    {
        // The BMS data has gone stale: nothing is confirmed allowed any more.  Sent for a few cycles
        // before going silent, so the inverter ramps both limits to 0 rather than keeping the last ones.
        chargeAllowed = false;
        dischargeAllowed = false;
    }
    const uint16_t chargeWatts = chargeAllowed ? limitWatts(settings.chargeCurrentLimitDeciAmps, packDeciVolts) : 0;
    const uint16_t dischargeWatts = dischargeAllowed ? limitWatts(settings.dischargeCurrentLimitDeciAmps, packDeciVolts) : 0;

    // 0x18F212F3 - main frame.  Sent first: the inverter divides the 0x0CF100C0 limits by the
    // voltage in here (it keeps the previous voltage until one arrives).
    // 0   SOC, 0.4 % per count                      SOFAR: SOC = d0 * 4 / 10.  SMILE5: SOC = d0 << 2 (0.1 %)
    // 1-2 Pack voltage, 0.02 V per count            SOFAR: CAPREF = d1..2 / 5 (0.1 V).  SMILE5: d1..2 << 1 (0.01 V)
    // 3-4 Current + 32000, 0.1 A, + = charging      Both: (d3..4 - 32000) * 10 -> 0.01 A
    // 5-6 Not known (decimal-packed by the SOFAR)   Sent as zero
    //     (clamped to +/-327.6 A: the SOFAR keeps the 0.01 A value in 16 bits)
    // 7   Battery type code                         54.0 V charge limit for 3, 13 (SMILE5 also 30, 33, 35),
    //                                               else 57.6 V.  SMILE5 discharge cut 45.0 / 48.0 V to match.
    //                                               SOFAR: 0x18 (24, M4856-P) counts modules as 56 Ah, other
    //                                               codes 112 Ah.
    {
        CanFrame f = makeFrame(ID_MAIN);
        f.data[0] = socCounts(status.soc);
        putBe16(f.data, 1, clampU16((int32_t)packDeciVolts * 5));
        int32_t current = batteryCurrentDeciAmps(status, settings);
        if (current > MAX_ENCODED_CURRENT_DECIAMPS) current = MAX_ENCODED_CURRENT_DECIAMPS;
        if (current < -MAX_ENCODED_CURRENT_DECIAMPS) current = -MAX_ENCODED_CURRENT_DECIAMPS;
        putBe16(f.data, 3, (uint16_t)(current + 32000));
        f.data[7] = settings.batteryTypeCode;
        out[n++] = f;
    }

    // 0x0CF100C0 - what the battery allows
    // 0   Flags: bits 7-6 = 01 charging allowed, bits 5-4 = 01 discharging allowed
    //     SOFAR: without the flag it takes 0 A for that direction (not the old limit), ramping to it
    //     by 10 A per frame, and back up the same way (0x500B8 / 0x500F2, 0x33E38).
    //     SMILE5: 00 in either pair is a defined "not allowed" state; 11 would keep the old state.
    // 1-2 Discharge power limit, W (inferred: SOFAR turns it into amps as d1..2 * 1000 / CAPREF)
    // 3-4 Charge power limit, W (likewise)
    // 5   Not known, zero
    // 6   Modules (56 Ah each)                       SOFAR: capacity = d6 * 56 Ah for type code 24.
    //                                                SMILE5: at most 6; 1 module caps both limits (50 A for 24)
    // 7   Not known, zero
    {
        CanFrame f = makeFrame(ID_LIMITS);
        f.data[0] = (uint8_t)((chargeAllowed ? 0x40 : 0x00) | (dischargeAllowed ? 0x10 : 0x00));
        putBe16(f.data, 1, dischargeWatts);
        putBe16(f.data, 3, chargeWatts);
        f.data[6] = modules;
        out[n++] = f;
    }

    // 0x181F17F3 - temperatures, each as degrees C + 40
    // 0 module, 1 lowest, 2 its sensor, 3 module, 4 highest, 5 its sensor
    // SOFAR: battery temperature = d4 - 40.  SMILE5: d1 - 40 and d4 - 40.
    {
        Extreme low, high;
        temperatureExtremes(status, low, high);
        CanFrame f = makeFrame(ID_TEMPERATURES);
        f.data[0] = 1;
        f.data[1] = clampU8(low.value + 40);
        f.data[2] = low.number;
        f.data[3] = 1;
        f.data[4] = clampU8(high.value + 40);
        f.data[5] = high.number;
        out[n++] = f;
    }

    // 0x18F214F3 - alarms.  SOFAR reads bit 5 of bytes 0 and 2-6.  All clear: the BMS protects the
    // pack itself, and the flags in 0x0CF100C0 already stop charging / discharging.
    {
        out[n++] = makeFrame(ID_ALARMS);
    }

    if (smile5 && settings.smile5ExtraFrames)
    {
        // 0x181E17F3 - lowest and highest cell, laid out like the temperatures:
        // 0 module, 1-2 lowest cell mV, 3 its number, 4 module, 5-6 highest cell mV, 7 its number
        CanFrame cells = makeFrame(ID_CELL_VOLTAGES);
        cells.data[0] = 1;
        putBe16(cells.data, 1, status.minCellMillivolts);
        cells.data[3] = status.cellWithLowestVoltage;
        cells.data[4] = 1;
        putBe16(cells.data, 5, status.maxCellMillivolts);
        cells.data[7] = status.cellWithHighestVoltage;
        out[n++] = cells;

        // 0x18F30001 - SOC per module, 0.4 % per count.  SMILE5: for each of its modules, d[i] << 2.
        CanFrame soc = makeFrame(ID_MODULE_SOC);
        for (uint8_t i = 0; i < modules && i < 8; i++)
        {
            soc.data[i] = socCounts(status.soc);
        }
        out[n++] = soc;
    }

    if (smile5 && settings.smile5Announce)
    {
        // 0x0CF200A0 - the SMILE5 sends this back whenever it receives it.  (A SOFAR sends it itself
        // in General Lithium mode, so we don't.)
        CanFrame f = makeFrame(ID_ANNOUNCE);
        memcpy(f.data, ANNOUNCE_PAYLOAD, sizeof(ANNOUNCE_PAYLOAD));
        out[n++] = f;
    }

    if (smile5 && settings.smile5StatusFrame && n < MAX_FRAMES)
    {
        // 0x185717F3 - byte 0 drives the SMILE5's handshake state machine; values not known yet.
        CanFrame f = makeFrame(ID_STATUS);
        f.data[0] = settings.smile5StatusValue;
        out[n++] = f;
    }

    if (summary)
    {
        summary->chargeAllowed = chargeAllowed;
        summary->dischargeAllowed = dischargeAllowed;
        summary->chargePowerWatts = chargeWatts;
        summary->dischargePowerWatts = dischargeWatts;
        summary->modules = modules;
        summary->chargeBackstopActive = chargeBackstop;
        summary->dischargeBackstopActive = dischargeBackstop;
    }
    return n;
}


const char* variantName(Variant variant)
{
    return variant == Variant::Smile5 ? "SMILE5" : "GENERAL_LITHIUM";
}

} // namespace LithiumCan
