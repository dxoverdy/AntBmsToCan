/*
AntBms.cpp

See AntBms.h

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "AntBms.h"

namespace AntBms
{

namespace
{

uint16_t get16(const uint8_t* frame, size_t i)
{
    return (uint16_t)((uint16_t(frame[i]) << 8) | uint16_t(frame[i + 1]));
}

uint32_t get32(const uint8_t* frame, size_t i)
{
    return (uint32_t(get16(frame, i)) << 16) | uint32_t(get16(frame, i + 2));
}

} // namespace


uint16_t calculateChecksum(const uint8_t frame[FRAME_LENGTH])
{
    uint16_t checksum = 0;
    for (size_t i = 4; i < FRAME_LENGTH - 2; i++)
    {
        checksum = (uint16_t)(checksum + frame[i]);
    }
    return checksum;
}


uint16_t frameChecksum(const uint8_t frame[FRAME_LENGTH])
{
    return get16(frame, FRAME_LENGTH - 2);
}


FrameResult decode(const uint8_t frame[FRAME_LENGTH], uint8_t expectedCells, Status& out)
{
    for (size_t i = 0; i < sizeof(HEADER); i++)
    {
        if (frame[i] != HEADER[i])
        {
            return FrameResult::BadHeader;
        }
    }

    if (calculateChecksum(frame) != frameChecksum(frame))
    {
        return FrameResult::BadChecksum;
    }

    //  123   0x0D: Battery strings (number of cells in series)
    const uint8_t cells = frame[123];
    if (cells == 0 || cells > MAX_CELLS || (expectedCells != 0 && cells != expectedCells))
    {
        return FrameResult::BadCellCount;
    }

    Status s = {};

    // Byte   Content                                   Unit
    //   4    Total voltage                             0.1 V
    s.totalVoltageDeciVolts = get16(frame, 4);

    //   6    Cell voltage 1 ... 68 Cell voltage 32     0.001 V
    s.cells = cells;
    for (size_t i = 0; i < cells; i++)
    {
        s.cellMillivolts[i] = get16(frame, 6 + i * 2);
    }

    //  70    Current (signed 32 bit)                   0.1 A
    s.currentDeciAmps = (int32_t)get32(frame, 70);

    //  74    SOC                                       1 %
    s.soc = frame[74];

    //  75    Total battery capacity setting            0.000001 Ah
    s.totalCapacityMicroAmpHours = get32(frame, 75);

    //  79    Battery capacity remaining                0.000001 Ah
    s.capacityRemainingMicroAmpHours = get32(frame, 79);

    //  83    Battery cycle capacity                    0.001 Ah
    s.cycleCapacityMilliAmpHours = get32(frame, 83);

    //  87    Uptime                                    1 s
    s.uptimeSeconds = get32(frame, 87);

    //  91    Temperatures 1-6 (signed 16 bit)          1 C
    //        MOSFET, Balancer, Sensor 1, Sensor 2, Sensor 3, Sensor 4
    for (size_t i = 0; i < TEMPERATURE_SENSORS; i++)
    {
        s.temperatures[i] = (int16_t)get16(frame, 91 + i * 2);
    }

    // 103    Charge MOSFET status
    s.chargeMosfetStatus = frame[103];

    // 104    Discharge MOSFET status
    s.dischargeMosfetStatus = frame[104];

    // 105    Balancer status
    s.balancerStatus = frame[105];

    // 106    Tire length (mm), 108 Pulses per week, 110 Relay switch - not used

    // 111    Current power (signed 32 bit)             1 W
    s.powerWatts = (int32_t)get32(frame, 111);

    // 115    Cell with the highest voltage
    s.cellWithHighestVoltage = frame[115];

    // 116    Maximum cell voltage                      0.001 V
    s.maxCellMillivolts = get16(frame, 116);

    // 118    Cell with the lowest voltage
    s.cellWithLowestVoltage = frame[118];

    // 119    Minimum cell voltage                      0.001 V
    s.minCellMillivolts = get16(frame, 119);

    // 121    Average cell voltage                      0.001 V
    s.averageCellMillivolts = get16(frame, 121);

    // 124    Discharge MOSFET D-S voltage, 126/128 MOSFET drive voltages, 130 comparator initial value,
    // 132    Balancing bitmask, 136 System log - not used
    // 138    Checksum

    out = s;
    return FrameResult::Ok;
}


const char* frameResultText(FrameResult result)
{
    switch (result)
    {
    case FrameResult::Ok: return "OK";
    case FrameResult::BadHeader: return "Bad header";
    case FrameResult::BadChecksum: return "Bad checksum";
    case FrameResult::BadCellCount: return "Unexpected cell count";
    }
    return "Unknown";
}


// Status texts as documented by https://github.com/syssi/esphome-ant-bms
const char* chargeMosfetStatusText(uint8_t status)
{
    static const char* const texts[] = {
        "Off", "On", "Overcharge protection", "Over current protection", "Battery full",
        "Total overvoltage", "Battery over temperature", "MOSFET over temperature", "Abnormal current",
        "Balance line dropped", "Motherboard over temperature", "Unknown", "Unknown",
        "Discharge MOSFET abnormality", "Unknown", "Manually turned off"
    };
    return status < sizeof(texts) / sizeof(texts[0]) ? texts[status] : "Unknown";
}


const char* dischargeMosfetStatusText(uint8_t status)
{
    static const char* const texts[] = {
        "Off", "On", "Over discharge protection", "Over current protection", "Unknown",
        "Total undervoltage", "Battery over temperature", "MOSFET over temperature", "Abnormal current",
        "Balance line dropped", "Motherboard over temperature", "Charge MOSFET on", "Short circuit protection",
        "Discharge MOSFET abnormality", "Start exception", "Manually turned off"
    };
    return status < sizeof(texts) / sizeof(texts[0]) ? texts[status] : "Unknown";
}


const char* balancerStatusText(uint8_t status)
{
    switch (status)
    {
    case 0: return "Off";
    case 1: return "Exceeds the limit equilibrium";
    case 2: return "Charge differential pressure balance";
    case 3: return "Balanced over temperature";
    case 4: return "Automatic equalization";
    case 10: return "Motherboard over temperature";
    }
    return "Unknown";
}


bool FrameParser::feed(uint8_t byte)
{
    if (_position < sizeof(HEADER))
    {
        if (byte == HEADER[_position])
        {
            _buffer[_position++] = byte;
            return false;
        }

        // Header mismatch: throw away what we had, but this byte may itself be the start of a header
        _discardedBytes += _position;
        if (byte == HEADER[0])
        {
            _buffer[0] = byte;
            _position = 1;
        }
        else
        {
            _position = 0;
            _discardedBytes++;
        }
        return false;
    }

    _buffer[_position++] = byte;

    if (_position == FRAME_LENGTH)
    {
        _position = 0;
        return true;
    }
    return false;
}


size_t FrameParser::abandonPartialFrame()
{
    const size_t abandoned = _position;
    _discardedBytes += _position;
    _position = 0;
    return abandoned;
}

} // namespace AntBms
