/*
TestBattery.h - a pretend ANT BMS, for bench testing an inverter without a battery.

Builds a complete, valid 140-byte ANT status frame (header, every field, checksum) from a few
adjustable values, starting from a frame captured on the real 22S LTO system.  The frame is fed
through the normal parser and validation, so test mode exercises exactly the same path as a real
BMS.  Switched on from Menu -> Debugging -> Test battery; never remembered across a restart.
Free of Arduino dependencies so it can be unit-tested on a PC.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/
#pragma once

#include <stdint.h>

#include "AntBms.h"

namespace TestBattery
{

struct Params
{
    uint8_t cells;                  // Must match the "Cells" setting or the frame is rejected (as a real one would be)
    uint16_t cellMillivolts;        // Average cell voltage
    uint16_t spreadMillivolts;      // Highest minus lowest cell
    uint8_t soc;                    // %
    int16_t currentDeciAmps;        // 0.1 A, positive = charging (converted to the ANT's own sign convention)
    bool antCurrentPositiveIsCharge;// The "Current sign" setting, so the inverter sees the sign asked for
    int8_t temperatureC;            // Cell sensors; the MOSFET and balancer read a few degrees warmer
    bool chargeMosfetOn;
    bool dischargeMosfetOn;
    uint32_t uptimeSeconds;         // BMS uptime field (so successive frames differ)
};

// The values the test battery starts with: the captured frame (56.0V, 99%, 22 cells around 2.54V)
Params defaults();

// Builds a complete frame, checksum included.
void buildFrame(const Params& params, uint8_t frame[AntBms::FRAME_LENGTH]);

// The captured frame itself (22S LTO, the live system, 2023)
extern const uint8_t CAPTURED_FRAME[AntBms::FRAME_LENGTH];

} // namespace TestBattery
