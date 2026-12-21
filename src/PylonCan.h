/*
PylonCan.h

Builds the Pylontech-compatible CAN frames (500 kbps, standard 11-bit IDs, little endian)
from a decoded ANT BMS status.  Free of Arduino dependencies so it can be unit-tested on a PC.

Reference: Pics/pylon-bms-protocol-can-can-20161103.pdf

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "AntBms.h"

namespace PylonCan
{

// Sent by the inverter roughly once a second (all zeros).  Useful as an "inverter is alive" indicator.
constexpr uint32_t ID_INVERTER_HEARTBEAT = 0x305;

constexpr uint32_t ID_LIMITS = 0x351;           // Charge voltage, charge/discharge current limits
constexpr uint32_t ID_SOC_SOH = 0x355;          // State of charge / health
constexpr uint32_t ID_VOLTAGE_CURRENT_TEMP = 0x356;
constexpr uint32_t ID_PROTECTION_ALARMS = 0x359;
constexpr uint32_t ID_REQUEST_FLAGS = 0x35C;    // Charge/discharge enable, force charge
constexpr uint32_t ID_MANUFACTURER = 0x35E;

constexpr size_t FRAME_COUNT = 6;


struct Frame
{
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
};


/*
LEGACY      Byte-for-byte what AntBmsToCan has sent since 2023 (and what the SOFAR is proven to accept).
            Includes its quirks: name reads "PYLOYLON", 0x359 and 0x35C are all zero, temperature is the MOSFET's.

PYLON_SPEC  Follows the Pylontech document:
            0x356 temperature = hottest connected cell sensor, DLC 6
            0x359 carries pack count 1 and 'P','N', DLC 7
            0x35C charge + discharge enable bits set (0xC0), or derived from BMS MOSFET state if
                  chargeDischargeEnableFromBms is set, DLC 2
            0x35E reads "PYLON   "
            0x351 and 0x355 are unchanged from LEGACY.
*/
enum class Profile : uint8_t
{
    Legacy,
    PylonSpec
};


struct Settings
{
    Profile profile;

    // Series cells.  The voltage limits are per cell multiplied by this.
    uint8_t cellCount;

    uint16_t chargeVoltageLimitPerCellMillivolts;       // CVL per cell
    uint16_t dischargeVoltageLimitPerCellMillivolts;    // DVL per cell
    int16_t chargeCurrentLimitDeciAmps;                 // CCL, 0.1 A
    int16_t dischargeCurrentLimitDeciAmps;              // DCL, 0.1 A

    // Pylontech convention is positive current = charging.
    // false: the ANT reading is negated before sending (AntBmsToCan's behaviour since 2023)
    // true:  the ANT reading is sent as is
    bool antCurrentPositiveIsCharge;

    // PylonSpec only: derive the 0x35C charge/discharge enable bits from the BMS MOSFET status
    // rather than always enabling both.
    bool chargeDischargeEnableFromBms;

    uint16_t stateOfHealthPercent;
};


/*
Fills 'out' with the frames to send, in sending order.  Returns the number of frames (FRAME_COUNT).
*/
size_t buildFrames(const AntBms::Status& status, const Settings& settings, Frame out[FRAME_COUNT]);


/*
Battery temperature in tenths of a degree, as used by 0x356 for the given profile.
*/
int16_t batteryTemperatureDeciCelsius(const AntBms::Status& status, Profile profile);


/*
Current in tenths of an amp as sent in 0x356 (Pylontech sign convention, clamped to 16 bit).
*/
int16_t batteryCurrentDeciAmps(const AntBms::Status& status, const Settings& settings);


const char* profileName(Profile profile);

} // namespace PylonCan
