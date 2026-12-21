/*
AntBms.h

ANT BMS serial protocol: the 140-byte status frame the BMS sends to its display.
This file is deliberately free of Arduino dependencies, so it can be unit-tested on a PC.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.

Frame layout credit: Sebastian Muszynski - https://github.com/syssi/esphome-ant-bms
*/

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace AntBms
{

// Fixed by the AntBMS protocol
constexpr size_t FRAME_LENGTH = 140;
constexpr size_t MAX_CELLS = 32;
constexpr size_t TEMPERATURE_SENSORS = 6;

// Every status frame starts with this
constexpr uint8_t HEADER[4] = { 0xAA, 0x55, 0xAA, 0xFF };

// What the display (or we, if there is no display) sends to ask for a status frame
constexpr uint8_t REQUEST_COMMAND[6] = { 0x5A, 0x5A, 0x00, 0x00, 0x01, 0x01 };

// Positions of each temperature sensor reading in Status::temperatures
enum TemperatureIndex : uint8_t
{
    TEMPERATURE_MOSFET = 0,
    TEMPERATURE_BALANCER = 1,
    TEMPERATURE_SENSOR_1 = 2,
    TEMPERATURE_SENSOR_2 = 3,
    TEMPERATURE_SENSOR_3 = 4,
    TEMPERATURE_SENSOR_4 = 5
};

// The ANT BMS reports -40C for a temperature sensor which is not connected
constexpr int16_t TEMPERATURE_NOT_CONNECTED = -40;

// MOSFET status value meaning "on / normal"
constexpr uint8_t MOSFET_STATUS_ON = 0x01;

// Balancer status value meaning "automatic equalisation" (i.e. balancing)
constexpr uint8_t BALANCER_STATUS_BALANCING = 0x04;


/*
Decoded status frame.  Values are kept in the BMS's native integer units; convert for display only.
*/
struct Status
{
    uint16_t totalVoltageDeciVolts;                 // 0.1 V
    int32_t currentDeciAmps;                        // 0.1 A, signed, sign convention as reported by the ANT BMS
    uint8_t soc;                                    // %
    uint32_t totalCapacityMicroAmpHours;            // 0.000001 Ah
    uint32_t capacityRemainingMicroAmpHours;        // 0.000001 Ah
    uint32_t cycleCapacityMilliAmpHours;            // 0.001 Ah
    uint32_t uptimeSeconds;                         // s
    int16_t temperatures[TEMPERATURE_SENSORS];      // C, see TemperatureIndex
    uint8_t chargeMosfetStatus;                     // see chargeMosfetStatusText()
    uint8_t dischargeMosfetStatus;                  // see dischargeMosfetStatusText()
    uint8_t balancerStatus;                         // see balancerStatusText()
    int32_t powerWatts;                             // W, as reported (zero on some older firmwares)
    uint8_t cellWithHighestVoltage;                 // 1 based
    uint16_t maxCellMillivolts;                     // mV
    uint8_t cellWithLowestVoltage;                  // 1 based
    uint16_t minCellMillivolts;                     // mV
    uint16_t averageCellMillivolts;                 // mV
    uint8_t cells;                                  // Number of cells in series ("battery strings")
    uint16_t cellMillivolts[MAX_CELLS];             // mV, only [0, cells) are valid
};


enum class FrameResult : uint8_t
{
    Ok,
    BadHeader,
    BadChecksum,
    BadCellCount
};


/*
Sum of bytes 4 to 137 inclusive, compared against the big endian value in bytes 138 and 139.
*/
uint16_t calculateChecksum(const uint8_t frame[FRAME_LENGTH]);
uint16_t frameChecksum(const uint8_t frame[FRAME_LENGTH]);


/*
Validates and decodes a complete frame.
expectedCells: if non-zero, the frame is rejected unless the BMS reports exactly this many cells.
               This guards the charge/discharge voltage limits (which scale by cell count) against a bad frame.
'out' is only written to when the result is FrameResult::Ok.
*/
FrameResult decode(const uint8_t frame[FRAME_LENGTH], uint8_t expectedCells, Status& out);


const char* frameResultText(FrameResult result);
const char* chargeMosfetStatusText(uint8_t status);
const char* dischargeMosfetStatusText(uint8_t status);
const char* balancerStatusText(uint8_t status);


/*
Byte-stream frame parser.

Feed it every byte received from the BMS line.  It hunts for the 4-byte header, then collects
the remaining bytes of the frame.  It never blocks and does not care who asked for the frame
(the display or us), so it works both when listening in on a display and when polling the BMS directly.

feed() returns true when a complete 140-byte frame (header matched, not yet validated) is
available via frame().  The frame must be consumed before the next call to feed().
*/
class FrameParser
{
public:
    bool feed(uint8_t byte);

    // Abandon a partially received frame (e.g. the line went quiet mid-frame).
    // Returns the number of bytes that were abandoned.
    size_t abandonPartialFrame();

    const uint8_t* frame() const { return _buffer; }
    size_t bytesInProgress() const { return _position; }

    // Total bytes thrown away while searching for a header (line noise, or joining part way through a frame)
    uint32_t discardedBytes() const { return _discardedBytes; }

private:
    uint8_t _buffer[FRAME_LENGTH] = { 0 };
    size_t _position = 0;
    uint32_t _discardedBytes = 0;
};

} // namespace AntBms
