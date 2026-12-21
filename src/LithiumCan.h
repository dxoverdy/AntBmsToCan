/*
LithiumCan.h

Builds the 29-bit (CAN 2.0B extended ID) battery frames of the protocol family that SOFAR calls
"General Lithium" and AlphaESS uses between a SMILE5 and its SMILE-BAT / M4856-P battery.
Free of Arduino dependencies so it can be unit-tested on a PC.

The same frames serve two inverters; only the bit rate and a few optional frames differ:

    ME3000SP set to "General Lithium"   250 kbit/s   the four frames the SOFAR reads
    AlphaESS SMILE5                     500 kbit/s   the same four, plus optional extras

Every byte is explained in buildFrames() and in docs/inverter-modes.md, which also says which
parts are proven by the decompiled inverter firmware (docs/03 and docs/08) and which are inferred.
Big-endian (high byte first) throughout, unlike the little-endian Pylontech frames.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "AntBms.h"
#include "CanFrame.h"

namespace LithiumCan
{

// Battery -> inverter
constexpr uint32_t ID_LIMITS = 0x0CF100C0;          // Charge/discharge allowed + power limits + module count
constexpr uint32_t ID_TEMPERATURES = 0x181F17F3;    // Lowest and highest temperature
constexpr uint32_t ID_MAIN = 0x18F212F3;            // SOC, voltage, current, battery type
constexpr uint32_t ID_ALARMS = 0x18F214F3;          // Alarm bits (sent all clear)
constexpr uint32_t ID_CELL_VOLTAGES = 0x181E17F3;   // SMILE5 extra: lowest and highest cell
constexpr uint32_t ID_MODULE_SOC = 0x18F30001;      // SMILE5 extra: SOC per module
constexpr uint32_t ID_STATUS = 0x185717F3;          // SMILE5: drives its handshake (experimental, Debugging menu)

// Both directions: the SOFAR sends it every cycle; a SMILE5 sends it back whenever it receives one.
constexpr uint32_t ID_ANNOUNCE = 0x0CF200A0;
constexpr uint8_t ANNOUNCE_PAYLOAD[8] = { 0xFF, 0x05, 0x02, 0x00, 0x01, 0x03, 0x01, 0x04 };

// SMILE5 -> battery: its wake / handshake frame (payload byte 1 = 0xAA, then 0x55)
constexpr uint32_t ID_SMILE5_HANDSHAKE = 0x0CF200C0;

constexpr size_t MAX_FRAMES = 8;

// Hysteresis for the charge/discharge backstops below (0.1 V): resume 0.3 V inside the limit.
constexpr uint16_t CUTOFF_HYSTERESIS_DECIVOLTS = 3;

// The inverters' own fixed limits, from their decompiled firmware (docs/03, docs/08), in mV.
// They charge to this voltage and hold it (the taper), and stop discharging at the floor.
// Which battery type codes get the 54.0 V group differs: ME3000SP 3 and 13 (its handler checks only
// those); SMILE5 3, 13, 30, 33 and 35 (flash 0x080097A2-0x08009818).
constexpr uint32_t INVERTER_CHARGE_MV_54V_GROUP = 54000;
constexpr uint32_t INVERTER_CHARGE_MV = 57600;                // Every other type code (24 = M4856-P)
constexpr uint32_t SOFAR_DISCHARGE_FLOOR_MV = 44500;          // ME3000SP General Lithium default (record 3)
constexpr uint32_t SMILE5_DISCHARGE_FLOOR_MV = 48000;         // SMILE5, 57.6 V group (type 24 etc.)
constexpr uint32_t SMILE5_DISCHARGE_FLOOR_MV_54V_GROUP = 45000;

// SMILE5: its BMS task keeps 6 module slots (flash 0x0800AA18) and reads one byte of 0x18F30001 per
// module, so more than 6 would make it read past the frame.
constexpr uint8_t SMILE5_MAX_MODULES = 6;

// 0x18F212F3 current: the ME3000SP keeps (d3..4 - 32000) * 10 in 16 bits (0.01 A), so anything past
// +/-327.6 A would wrap and flip sign.  Clamped to this (0.1 A) before encoding.
constexpr int16_t MAX_ENCODED_CURRENT_DECIAMPS = 3276;

// When the BMS data goes stale: cycles sent with both flags clear and 0 W before going silent.
// The ME3000SP ramps a limit to 0 by 10 A per 0x0CF100C0 frame once its flag is clear (0x500B8 /
// 0x500F2 + 0x33E38), and its limit can be up to 65 A: 7 frames.  The SMILE5 clears its charge
// request at once and wipes everything 10 s after the last frame.  (ME3000 Pylon just goes silent.)
constexpr uint8_t STALE_WIND_DOWN_CYCLES = 7;

// A backstop only acts when our limit is tighter than the inverter's own by more than this.
// Otherwise the inverter's own limit already does the job and we stay out of its way.
constexpr uint32_t BACKSTOP_MARGIN_MV = 100;

// Capacity of one AlphaESS M4856-P module, which is what the module count is counted in.
constexpr uint32_t MODULE_AMP_HOURS = 56;


enum class Variant : uint8_t
{
    SofarGeneralLithium,    // ME3000SP: the four frames its handler reads
    Smile5                  // AlphaESS SMILE5: the same, plus the optional frames below
};


struct Settings
{
    Variant variant;
    uint8_t cellCount;
    uint16_t chargeVoltageLimitPerCellMillivolts;       // CVL per cell: charging stops at cells x this
    uint16_t dischargeVoltageLimitPerCellMillivolts;    // DVL per cell: discharging stops at cells x this
    int16_t chargeCurrentLimitDeciAmps;                 // CCL, 0.1 A
    int16_t dischargeCurrentLimitDeciAmps;              // DCL, 0.1 A
    bool antCurrentPositiveIsCharge;                    // As PylonCan
    bool chargeDischargeEnableFromBms;                  // Follow the BMS MOSFETs
    uint8_t batteryTypeCode;                            // 0x18F212F3 byte 7 (24 = M4856-P)
    uint8_t modules;                                    // 0x0CF100C0 byte 6; 0 = from BMS capacity
    bool smile5Announce;                                // SMILE5: send 0x0CF200A0
    bool smile5ExtraFrames;                             // SMILE5: send 0x181E17F3 and 0x18F30001
    bool smile5StatusFrame;                             // SMILE5: send 0x185717F3 (Debugging menu)
    uint8_t smile5StatusValue;                          // ... with this in byte 0
    bool withdraw;                                      // BMS data stale: nothing allowed, 0 W (wind-down)
};


/*
Carried from one cycle to the next: whether charging/discharging has been stopped by the
voltage backstops (they release with hysteresis, so they don't flick on and off).
*/
struct Guard
{
    bool chargeStopped = false;
    bool dischargeStopped = false;
};


/*
What was decided this cycle, for the display and logs.
*/
struct Summary
{
    bool chargeAllowed;
    bool dischargeAllowed;
    uint16_t chargePowerWatts;
    uint16_t dischargePowerWatts;
    uint8_t modules;
    bool chargeBackstopActive;      // Our CVL is tighter than the inverter's own charge voltage
    bool dischargeBackstopActive;   // Our DVL is tighter than the inverter's own discharge floor
};


/*
Fills 'out' with the frames to send, in sending order.  Returns the number of frames.
*/
size_t buildFrames(const AntBms::Status& status, const Settings& settings, Guard& guard,
                   CanFrame out[MAX_FRAMES], Summary* summary = nullptr);

// Current in tenths of an amp as sent (positive = charging).
int16_t batteryCurrentDeciAmps(const AntBms::Status& status, const Settings& settings);

// SOC as sent: 0.4 % per count, 0..250
uint8_t socCounts(uint8_t socPercent);

// Modules as sent (settings.modules, or worked out from the BMS capacity, at least 1; SMILE5 at most 6)
uint8_t moduleCount(const AntBms::Status& status, const Settings& settings);

const char* variantName(Variant variant);

} // namespace LithiumCan
