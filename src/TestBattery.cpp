/*
TestBattery.cpp - see TestBattery.h

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "TestBattery.h"

#include <string.h>

namespace TestBattery
{

// 22S LTO frame captured from the live system: 56.0 V, ANT current +4.3 A, 99 %, 120 Ah capacity,
// cells 2.500-2.573 V, MOSFET 20 C, cell sensors 17/17/18/18 C, both MOSFETs on.
const uint8_t CAPTURED_FRAME[AntBms::FRAME_LENGTH] = {0xAA, 0x55, 0xAA, 0xFF, 0x02, 0x30, 0x09, 0xE4, 0x09, 0xE5, 0x09, 0xE5, 0x09, 0xE4, 0x09, 0xE6, 0x09, 0xE6, 0x09, 0xC4, 0x09, 0xE8, 0x09, 0xE8, 0x09, 0xE9, 0x09, 0xE8, 0x09, 0xE9, 0x09, 0xFE, 0x0A, 0x0B, 0x0A, 0x05, 0x0A, 0x09, 0x0A, 0x06, 0x0A, 0x0D, 0x09, 0xDE, 0x0A, 0x0A, 0x0A, 0x04, 0x0A, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2B, 0x63, 0x07, 0x27, 0x0E, 0x00, 0x06, 0xF4, 0xFA, 0x25, 0x00, 0xE8, 0xAF, 0xE2, 0x01, 0xFF, 0xC9, 0x8B, 0x00, 0x14, 0x00, 0x13, 0x00, 0x11, 0x00, 0x11, 0x00, 0x12, 0x00, 0x12, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0xF0, 0x12, 0x0A, 0x0D, 0x07, 0x09, 0xC4, 0x09, 0xF1, 0x16, 0xFF, 0xFF, 0x00, 0x7E, 0x00, 0x7A, 0x02, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D, 0x8D};

namespace
{

void put16(uint8_t* frame, size_t i, uint16_t value)
{
    frame[i] = (uint8_t)(value >> 8);
    frame[i + 1] = (uint8_t)(value & 0xFF);
}

void put32(uint8_t* frame, size_t i, uint32_t value)
{
    put16(frame, i, (uint16_t)(value >> 16));
    put16(frame, i + 2, (uint16_t)(value & 0xFFFF));
}

uint32_t get32(const uint8_t* frame, size_t i)
{
    return ((uint32_t)frame[i] << 24) | ((uint32_t)frame[i + 1] << 16) | ((uint32_t)frame[i + 2] << 8) | frame[i + 3];
}

} // namespace


Params defaults()
{
    Params p;
    p.cells = 22;
    p.cellMillivolts = 2545;
    p.spreadMillivolts = 73;
    p.soc = 99;
    p.currentDeciAmps = -43;            // The capture: ANT +4.3 A, which AntBmsToCan has always sent as -4.3 A
    p.antCurrentPositiveIsCharge = false;
    p.temperatureC = 17;
    p.chargeMosfetOn = true;
    p.dischargeMosfetOn = true;
    p.uptimeSeconds = 0;
    return p;
}


void buildFrame(const Params& params, uint8_t frame[AntBms::FRAME_LENGTH])
{
    memcpy(frame, CAPTURED_FRAME, AntBms::FRAME_LENGTH);

    const uint8_t cells = params.cells == 0 ? 1 : (params.cells > AntBms::MAX_CELLS ? AntBms::MAX_CELLS : params.cells);

    // Cells: one lowest (a third of the way along), one highest (two thirds), the rest spread
    // between them in a fixed pseudo-random pattern, so the page shows a believable pack.
    const int32_t low = (int32_t)params.cellMillivolts - params.spreadMillivolts / 2;
    const int32_t high = low + params.spreadMillivolts;
    const uint8_t lowCell = cells / 3;
    const uint8_t highCell = cells > 1 ? (uint8_t)((2 * cells) / 3) : 0;
    uint32_t seed = 12345;
    uint32_t sum = 0;
    for (uint8_t i = 0; i < AntBms::MAX_CELLS; i++)
    {
        int32_t mv = 0;
        if (i < cells)
        {
            seed = seed * 1103515245UL + 12345UL;
            const int32_t inner = params.spreadMillivolts > 2 ? (int32_t)((seed >> 16) % (params.spreadMillivolts - 1)) + 1 : 0;
            mv = i == lowCell ? low : (i == highCell ? high : low + inner);
            if (mv < 0) mv = 0;
            sum += (uint32_t)mv;
        }
        put16(frame, 6 + i * 2, (uint16_t)mv);
    }
    const uint16_t totalDeciVolts = (uint16_t)(sum / 100);
    put16(frame, 4, totalDeciVolts);

    // Current in the ANT's own convention (AntBmsToCan normally negates it)
    const int32_t antCurrent = params.antCurrentPositiveIsCharge ? params.currentDeciAmps : -params.currentDeciAmps;
    put32(frame, 70, (uint32_t)antCurrent);

    frame[74] = params.soc > 100 ? 100 : params.soc;

    // Capacity remaining follows the SOC; the total stays the capture's 120 Ah
    const uint32_t total = get32(frame, 75);
    put32(frame, 79, (uint32_t)(((uint64_t)total * frame[74]) / 100));

    put32(frame, 87, params.uptimeSeconds);

    // Temperatures: MOSFET, balancer, sensors 1-4
    const int16_t t = params.temperatureC;
    const int16_t temps[AntBms::TEMPERATURE_SENSORS] = { (int16_t)(t + 3), (int16_t)(t + 2), t, t, (int16_t)(t + 1), (int16_t)(t + 1) };
    for (size_t i = 0; i < AntBms::TEMPERATURE_SENSORS; i++)
    {
        put16(frame, 91 + i * 2, (uint16_t)temps[i]);
    }

    frame[103] = params.chargeMosfetOn ? AntBms::MOSFET_STATUS_ON : 0;
    frame[104] = params.dischargeMosfetOn ? AntBms::MOSFET_STATUS_ON : 0;

    // Power, W: (0.1 V * 0.1 A) / 100, in the ANT's sign
    put32(frame, 111, (uint32_t)(((int32_t)totalDeciVolts * antCurrent) / 100));

    frame[115] = (uint8_t)(highCell + 1);
    put16(frame, 116, (uint16_t)high);
    frame[118] = (uint8_t)(lowCell + 1);
    put16(frame, 119, (uint16_t)(low < 0 ? 0 : low));
    put16(frame, 121, (uint16_t)(sum / cells));
    frame[123] = cells;

    put16(frame, AntBms::FRAME_LENGTH - 2, AntBms::calculateChecksum(frame));
}

} // namespace TestBattery
