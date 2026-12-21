/*
Name:		AntBmsToCan
Created:	11/Oct/2023
Author:		Daniel Young

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.

Notes

First, go and customise settings at the top of this file until you see END OF BASIC SETTINGS!

How it works
- Every byte the ANT BMS sends is fed into a non-blocking frame parser (AntBms.h).  Each valid frame
  (header, checksum and cell count all correct) replaces the latest known battery status.
- Independently, once a second, the latest status is encoded (PylonCan.h) and sent to the inverter.
- If no valid frame has been received for BMS_STALE_TIMEOUT, CAN sending stops so the inverter
  falls back to its own fault handling rather than acting on stale data.

With thanks to the following whose heavy lifting both inspired this particular development:
Sebastian Muszynski - https://github.com/syssi/esphome-ant-bms
JuWorkshop - https://github.com/JuWorkshop/AntBms-to-Ve.Can-Victron-Venus
SetFireLabs - https://www.setfirelabs.com/green-energy/pylontech-can-reading-can-replication

*/

#include <Arduino.h>
#include <SPI.h>
#include <inttypes.h>
#include <stdarg.h>
#include <esp_task_wdt.h>
#include <mcp_can.h>

#include "AntBms.h"
#include "PylonCan.h"


// Log levels, used by LOG_LEVEL below
#define LOG_LEVEL_NONE  0   // Nothing
#define LOG_LEVEL_ERROR 1   // Problems only
#define LOG_LEVEL_INFO  2   // Problems, plus a one line summary per CAN cycle
#define LOG_LEVEL_DEBUG 3   // Everything: raw BMS frames, decoded values, every CAN frame sent and received

// CAN profiles, used by CAN_PROFILE below
#define CAN_PROFILE_LEGACY      0
#define CAN_PROFILE_PYLON_SPEC  1


// START OF BASIC SETTINGS

// If you want to use WiFi to report information to an MQTT broker, uncomment the following line.
// WiFi and MQTT no longer block the CAN messages, however until Phase 2 of development (WiFi/MQTT moved
// to its own task) they can still delay a CAN cycle by up to a few seconds when the broker is unreachable.
// Recommended for testing only for now.
//#define USE_WIFI_AND_MQTT

#ifdef USE_WIFI_AND_MQTT
// Update with your WiFi Access Point details
#define WIFI_SSID		"NoDeal"
#define WIFI_PASSWORD	""

// Update with your MQTT Broker details
#define MQTT_SERVER	"192.168.1.253"
#define MQTT_PORT	1883
#define MQTT_USERNAME	"battery"			// Empty string for none.
#define MQTT_PASSWORD	"Switch1"

// The device name is used as the MQTT base topic and presence on the network.
// If you need more than one AntBmsToCan on your network, give them unique names.
#define DEVICE_NAME "AntBmsToCan"
#endif


// Number of cells in series in your battery.
// Frames from the BMS reporting a different number of cells are rejected, which prevents a corrupt
// frame from changing the charge/discharge voltages sent to the inverter (they scale by cell count).
#define CELL_COUNT 22


// "Charge Voltage Limit (CVL)"
// This is the millivolts representing max charge of an individual cell.
// For example, this was built for an LTO setup of 22 in series, where the max voltage per cell was requested at 2.618V
// The number here is multiplied by CELL_COUNT to give a maximum voltage.
// i.e. 22 * 2618 = 57596 / 1000 = 57.596 V, sent to the inverter as 57.5 V (tenths of a volt, truncated)
#define CHARGE_VOLTAGE_LIMIT_CVL_IN_MILLIVOLTS 2618

// "Charge Current Limit (CCL)"
// This is the max charge current in 0.1A (tenths) of an amp.
// i.e. 400 = 40A
#define CHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP 400

// "Discharge Current Limit (DCL)"
// This is the max discharge current in 0.1A (tenths) of an amp.
// i.e. 400 = 40A
#define DISCHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP 400

// "Discharge Voltage Limit (DVL)"
// This is the millivolts representing min charge of an individual cell.
// For example, this was built for an LTO setup of 22 in series, where the min voltage per cell was requested at 1.950V
// The number here is multiplied by CELL_COUNT to give a minimum voltage.
// i.e. 22 * 1950 = 42900 / 1000 = 42.900 V
#define DISCHARGE_VOLTAGE_LIMIT_DVL_IN_MILLIVOLTS 1950


// Which flavour of CAN messages to send.  See the README for a byte by byte comparison.
// CAN_PROFILE_LEGACY     - Exactly what AntBmsToCan has always sent.  Proven on a SOFAR ME3000SP.
// CAN_PROFILE_PYLON_SPEC - Follows the Pylontech document to the letter.
#define CAN_PROFILE CAN_PROFILE_LEGACY

// CAN_PROFILE_PYLON_SPEC only.
// false - 0x35C always tells the inverter charging and discharging are allowed.
// true  - 0x35C allows charging only while the BMS charge MOSFET is on, and discharging only while the
//         discharge MOSFET is on.  More protective, but only enable once you've seen your BMS's statuses.
#define CAN_SPEC_ENABLE_FLAGS_FROM_BMS false

// The inverter expects positive current = charging.
// false - the ANT reading is negated (how AntBmsToCan has always behaved)
// true  - the ANT reading is sent as is
// To check: when the battery is charging, look at "current" in the serial output (LOG_LEVEL_DEBUG) or MQTT.
// If it is positive while charging, set this to true.
#define ANT_CURRENT_POSITIVE_IS_CHARGE false

// END OF BASIC SETTINGS





// START OF ADVANCED SETTINGS

// How much to write to the USB serial port.  See LOG_LEVEL_ above.
#define LOG_LEVEL LOG_LEVEL_INFO

// How frequently to send the CAN messages to the inverter.  The Pylontech protocol specifies 1 second.
#define CAN_SEND_INTERVAL 1000

// Ask the BMS for its status this often.  Only has an effect when the ESP32's TX is wired to the BMS's RX
// (i.e. no ANT display).  With a display connected, the display does the asking and we just listen.
#define BMS_SEND_REQUESTS true
#define BMS_REQUEST_INTERVAL 1000

// If no valid BMS frame has been received for this long, stop sending CAN so the inverter fails safe.
#define BMS_STALE_TIMEOUT 10000

// A BMS frame takes ~73ms to arrive at 19200 baud with no gaps.  If the line goes quiet for this long
// part way through a frame, the partial frame is thrown away.
#define BMS_FRAME_GAP_TIMEOUT 50

// How many times to try each CAN frame before giving up on it for this cycle
#define CAN_SEND_ATTEMPTS 3

// One shot mode: the MCP2515 tries each frame exactly once (no automatic hardware retransmission).
// AntBmsToCan has always used one shot mode; failures are now detected and retried by CAN_SEND_ATTEMPTS.
#define CAN_ONE_SHOT_MODE true

// How frequently to check the MCP2515 is still configured correctly (and re-initialise it if not)
#define CAN_HEALTH_CHECK_INTERVAL 5000

// If the main loop stalls for this long, the ESP32 restarts itself
#define WATCHDOG_TIMEOUT_SECONDS 8

// For debugging, feeds a fixed BMS frame (see TEST_FRAME below) into the parser every BMS_REQUEST_INTERVAL
// instead of reading the BMS.
#define USE_FIXED_MESSAGE_FOR_DEBUGGING false

// The BMS may run a later firmware which exposes power as a value
// This set to false will use voltage * current to derive power.  Set to true will use the reading.
// I'd leave as true but if you get no power, try swapping to false
#define SUPPORTS_NEW_COMMANDS true

// If you only want to talk to the BMS and send CAN while a pin is held at 3.3V, uncomment USE_SHORTING_PIN.
// The pin is pulled down internally, so leaving it disconnected means "off".
//#define USE_SHORTING_PIN
#define SHORTING_PIN 13

#ifdef USE_WIFI_AND_MQTT
// How frequently to send the BMS details over MQTT
#define MQTT_SEND_INTERVAL 10000

// Buffer for building the MQTT details payload
#define MQTT_PAYLOAD_SIZE 3072

// Limits on how often we try to (re)connect, each attempt can block for a couple of seconds
#define WIFI_RECONNECT_INTERVAL 30000
#define MQTT_RECONNECT_INTERVAL 15000
#define MQTT_SOCKET_TIMEOUT_SECONDS 2
#endif

// END OF ADVANCED SETTINGS





// START OF FIXED SETTINGS, SHOULD NOT NEED MODIFYING

// MCP2515 SPI chip select (VSPI CS)
#define MCP2515_CS 5
// MCP2515 interrupt pin.  Not wired or used, but configured as an input for safety.
#define MCP2515_INT 26

// BMS RX and TX Pins (UART 2)
#define BMS_RX_PIN 16
#define BMS_TX_PIN 17

// Baud Rates
#define BMS_BAUD_RATE 19200
#define ESP_DEBUGGING_BAUD_RATE 115200

// MCP2515 registers and bits we inspect directly (the MCP_CAN library keeps its register access private)
#define MCP2515_SPI_READ        0x03
#define MCP2515_SPI_BIT_MODIFY  0x05
#define MCP2515_REG_CANSTAT     0x0E
#define MCP2515_REG_CANCTRL     0x0F
#define MCP2515_TXB_ABTF        0x40    // Message aborted
#define MCP2515_TXB_MLOA        0x20    // Message lost arbitration
#define MCP2515_TXB_TXERR       0x10    // Transmission error (incl. no ACK)
#define MCP2515_TXB_TXREQ       0x08    // Transmit pending

// END OF FIXED SETTINGS



#if LOG_LEVEL >= LOG_LEVEL_ERROR
#define LOG_ERROR(...) Serial.printf(__VA_ARGS__)
#else
#define LOG_ERROR(...) do {} while (0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_INFO
#define LOG_INFO(...) Serial.printf(__VA_ARGS__)
#else
#define LOG_INFO(...) do {} while (0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_DEBUG
#define LOG_DEBUG(...) Serial.printf(__VA_ARGS__)
#else
#define LOG_DEBUG(...) do {} while (0)
#endif


#ifdef USE_WIFI_AND_MQTT
#include <WiFi.h>
#include <PubSubClient.h>
#endif


// Prototypes
void setup();
void loop();
bool checkTimer(uint32_t* lastRun, uint32_t interval);
bool operationEnabled();
void serviceBmsUart();
void handleBmsByte(uint8_t byte);
void processBmsFrame(const uint8_t* frame);
void requestBmsStatus();
void printStatus(const AntBms::Status& status);
void printRawFrame(const uint8_t* frame);
bool canInit();
void canSendCycle();
uint8_t canSendFrame(const PylonCan::Frame& frame);
int8_t canPrepareTxBuffer();
void canHealthCheck();
void checkReceiveMCPCAN();
const char* canResultText(uint8_t canResult);
uint8_t mcpReadRegister(uint8_t address);
void mcpBitModify(uint8_t address, uint8_t mask, uint8_t value);

enum MqttEvent : uint8_t
{
    EVENT_BMS_NOT_ENOUGH_DATA,
    EVENT_BMS_FAILED_CHECKSUM,
    EVENT_BMS_BAD_CELL_COUNT,
    EVENT_CAN_FAIL_SEND,
    EVENT_CAN_TX_ERROR_COUNT,
    EVENT_COUNT
};
void queueMqttEvent(MqttEvent event, const char* format, ...) __attribute__((format(printf, 2, 3)));

#ifdef USE_WIFI_AND_MQTT
void wifiService();
void mqttService();
void publishDetails();
void payloadBegin();
void payloadAppend(const char* format, ...) __attribute__((format(printf, 1, 2)));
#endif





// CODE ONWARDS


HardwareSerial _bms(2); // UART 2 (GPIO16 RX2, GPIO17 TX2)

// Main MCP_CAN object
MCP_CAN CAN0(MCP2515_CS);

// Turns the stream of bytes from the BMS into frames
AntBms::FrameParser _parser;

// The latest valid status from the BMS, and when it arrived
AntBms::Status _status = {};
bool _haveStatus = false;
uint32_t _statusMillis = 0;

// Totals for racking up
struct Counters
{
    uint32_t bmsValidFrames;
    uint32_t bmsBadChecksum;
    uint32_t bmsBadCellCount;
    uint32_t bmsPartialFrames;
    uint32_t canCyclesOk;
    uint32_t canCyclesFailed;
    uint32_t canFramesFailed;
    uint32_t canCyclesSkippedStale;
    uint32_t canReinitialisations;
    uint32_t inverterHeartbeats;
    uint32_t lastInverterHeartbeatMillis;
};
Counters _counters = {};

static const PylonCan::Settings CAN_SETTINGS = {
    CAN_PROFILE == CAN_PROFILE_PYLON_SPEC ? PylonCan::Profile::PylonSpec : PylonCan::Profile::Legacy,
    CELL_COUNT,
    CHARGE_VOLTAGE_LIMIT_CVL_IN_MILLIVOLTS,
    DISCHARGE_VOLTAGE_LIMIT_DVL_IN_MILLIVOLTS,
    CHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP,
    DISCHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP,
    ANT_CURRENT_POSITIVE_IS_CHARGE,
    CAN_SPEC_ENABLE_FLAGS_FROM_BMS,
    100 // State of health, placeholder
};

static_assert(CELL_COUNT >= 1 && CELL_COUNT <= AntBms::MAX_CELLS, "CELL_COUNT must be between 1 and 32");


#if USE_FIXED_MESSAGE_FOR_DEBUGGING
// 8S LiFePO4 bench test frame (will be rejected unless CELL_COUNT is 8)
//static const uint8_t TEST_FRAME[AntBms::FRAME_LENGTH] = {0xAA, 0x55, 0xAA, 0xFF, 0x01, 0x06, 0x0C, 0xCF, 0x0C, 0xC9, 0x0C, 0xCB, 0x0C, 0xCF, 0x0C, 0xCF, 0x0C, 0xD0, 0x0C, 0xCF, 0x0C, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFA, 0xF0, 0x80, 0x00, 0x0B, 0xEB, 0xC2, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0xE8, 0x28, 0x00, 0x0E, 0x00, 0x0D, 0x00, 0x0C, 0x00, 0x0A, 0xFF, 0xD8, 0xFF, 0xD8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x27, 0x0F, 0x06, 0x0C, 0xD0, 0x10, 0x0C, 0xC3, 0x0C, 0xCC, 0x08, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x02, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0xD3};

// 22S LTO frame captured from the live system
static const uint8_t TEST_FRAME[AntBms::FRAME_LENGTH] = {0xAA, 0x55, 0xAA, 0xFF, 0x02, 0x30, 0x09, 0xE4, 0x09, 0xE5, 0x09, 0xE5, 0x09, 0xE4, 0x09, 0xE6, 0x09, 0xE6, 0x09, 0xC4, 0x09, 0xE8, 0x09, 0xE8, 0x09, 0xE9, 0x09, 0xE8, 0x09, 0xE9, 0x09, 0xFE, 0x0A, 0x0B, 0x0A, 0x05, 0x0A, 0x09, 0x0A, 0x06, 0x0A, 0x0D, 0x09, 0xDE, 0x0A, 0x0A, 0x0A, 0x04, 0x0A, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2B, 0x63, 0x07, 0x27, 0x0E, 0x00, 0x06, 0xF4, 0xFA, 0x25, 0x00, 0xE8, 0xAF, 0xE2, 0x01, 0xFF, 0xC9, 0x8B, 0x00, 0x14, 0x00, 0x13, 0x00, 0x11, 0x00, 0x11, 0x00, 0x12, 0x00, 0x12, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0xF0, 0x12, 0x0A, 0x0D, 0x07, 0x09, 0xC4, 0x09, 0xF1, 0x16, 0xFF, 0xFF, 0x00, 0x7E, 0x00, 0x7A, 0x02, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D, 0x8D};
#endif


#ifdef USE_WIFI_AND_MQTT
WiFiClient _wifi;
PubSubClient _mqtt(_wifi);

static char _mqttPayload[MQTT_PAYLOAD_SIZE];
static size_t _payloadLength = 0;
static bool _payloadOverflow = false;

struct PendingEvent
{
    bool pending;
    char payload[96];
};
static PendingEvent _events[EVENT_COUNT] = {};

// Topics (appended to DEVICE_NAME) for each MqttEvent
static const char* const EVENT_TOPICS[EVENT_COUNT] = {
    "/bms/notenoughdata",
    "/bms/failedchecksum",
    "/bms/badcellcount",
    "/can/failsend",
    "/can/txerrorcount"
};
#define MQTT_BMS_DETAILS "/bms/details"
#endif




/*
setup()

The setup function runs once when you press reset or power the board
*/
void setup()
{
    // Watch the loop task: if it ever stalls for WATCHDOG_TIMEOUT_SECONDS, restart
    esp_task_wdt_init(WATCHDOG_TIMEOUT_SECONDS, true);
    esp_task_wdt_add(NULL);

    // UART 0 for USB debugging (GPIO1 TX, GPIO3 RX).  A transmit buffer means logging doesn't block.
    Serial.setTxBufferSize(1024);
    Serial.begin(ESP_DEBUGGING_BAUD_RATE);

    LOG_INFO("\r\nAntBmsToCan starting.  CAN profile %s, %d cells, CVL %d mV/cell, DVL %d mV/cell, CCL %d dA, DCL %d dA\r\n",
        PylonCan::profileName(CAN_SETTINGS.profile), CELL_COUNT,
        CHARGE_VOLTAGE_LIMIT_CVL_IN_MILLIVOLTS, DISCHARGE_VOLTAGE_LIMIT_DVL_IN_MILLIVOLTS,
        CHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP, DISCHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP);

    // UART 2 for the BMS.  A generous receive buffer means a slow loop never loses bytes.
    _bms.setRxBufferSize(1024);
    _bms.begin(BMS_BAUD_RATE, SERIAL_8N1, BMS_RX_PIN, BMS_TX_PIN);

    // LED Output, toggles on every valid BMS frame
    pinMode(LED_BUILTIN, OUTPUT);

#ifdef USE_SHORTING_PIN
    // Held high by 3.3V to enable, pulled down internally otherwise
    pinMode(SHORTING_PIN, INPUT_PULLDOWN);
#endif

    // Not used, but don't leave it floating
    pinMode(MCP2515_INT, INPUT_PULLUP);

    // Kick off the CAN port.  If the MCP2515 won't start, restart the whole ESP32 and try again.
    uint8_t attempts = 0;
    while (!canInit())
    {
        esp_task_wdt_reset();
        if (++attempts >= 20)
        {
            LOG_ERROR("MCP2515 failed to initialise, restarting\r\n");
            Serial.flush();
            ESP.restart();
        }
        delay(500);
    }

#ifdef USE_WIFI_AND_MQTT
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(DEVICE_NAME);
    WiFi.setAutoReconnect(true);

    _mqtt.setServer(MQTT_SERVER, MQTT_PORT);
    _mqtt.setSocketTimeout(MQTT_SOCKET_TIMEOUT_SECONDS);
    if (!_mqtt.setBufferSize(MQTT_PAYLOAD_SIZE + 256))
    {
        LOG_ERROR("MQTT: couldn't allocate a %d byte buffer\r\n", MQTT_PAYLOAD_SIZE + 256);
    }
#endif
}


/*
loop()

Main program loop.  Nothing in here should block for long; the watchdog restarts the ESP32 if it does.
*/
void loop()
{
    static uint32_t lastBmsRequest = 0;
    static uint32_t lastCanSend = 0;
    static uint32_t lastCanHealthCheck = 0;

    esp_task_wdt_reset();

    // Consume whatever the BMS has sent since last time
    serviceBmsUart();

    if (operationEnabled())
    {
        if (checkTimer(&lastBmsRequest, BMS_REQUEST_INTERVAL))
        {
            requestBmsStatus();
        }

        if (checkTimer(&lastCanSend, CAN_SEND_INTERVAL))
        {
            canSendCycle();
        }
    }

    // Consume anything the inverter sent us (we only use it to spot its heartbeat)
    checkReceiveMCPCAN();

    if (checkTimer(&lastCanHealthCheck, CAN_HEALTH_CHECK_INTERVAL))
    {
        canHealthCheck();
    }

#ifdef USE_WIFI_AND_MQTT
    wifiService();
    mqttService();
#endif

    // Let lower priority tasks (and the idle task) run
    delay(1);
}


/*
checkTimer()

If at least 'interval' ms have passed since *lastRun, updates *lastRun and returns true.

Unsigned subtraction (now - *lastRun) gives the correct elapsed time even when millis() wraps
around after ~49.7 days, so no special handling is needed.
*/
bool checkTimer(uint32_t* lastRun, uint32_t interval)
{
    const uint32_t now = millis();

    if ((uint32_t)(now - *lastRun) >= interval)
    {
        *lastRun = now;
        return true;
    }

    return false;
}


/*
operationEnabled()

Whether we should be talking to the BMS and inverter (see USE_SHORTING_PIN)
*/
bool operationEnabled()
{
#ifdef USE_SHORTING_PIN
    return digitalRead(SHORTING_PIN) == HIGH;
#else
    return true;
#endif
}





/*
serviceBmsUart()

Feeds every waiting byte from the BMS into the frame parser.  Never waits for data.
*/
void serviceBmsUart()
{
    static uint32_t lastByteMillis = 0;

#if !USE_FIXED_MESSAGE_FOR_DEBUGGING
    int available = _bms.available();
    while (available-- > 0)
    {
        const int c = _bms.read();
        if (c < 0)
        {
            break;
        }
        lastByteMillis = millis();
        handleBmsByte((uint8_t)c);
    }
#endif

    // The line went quiet part way through a frame, so the rest isn't coming
    if (_parser.bytesInProgress() > 0 && (uint32_t)(millis() - lastByteMillis) > BMS_FRAME_GAP_TIMEOUT)
    {
        const size_t abandoned = _parser.abandonPartialFrame();
        _counters.bmsPartialFrames++;
        LOG_INFO("BMS: incomplete frame, %u of %u bytes received\r\n", (unsigned)abandoned, (unsigned)AntBms::FRAME_LENGTH);
        queueMqttEvent(EVENT_BMS_NOT_ENOUGH_DATA, "{\"bytesReceived\":%u}", (unsigned)abandoned);
    }
}


void handleBmsByte(uint8_t byte)
{
    if (_parser.feed(byte))
    {
        processBmsFrame(_parser.frame());
    }
}


/*
processBmsFrame()

Validates a complete frame and, if good, makes it the latest status.
*/
void processBmsFrame(const uint8_t* frame)
{
    AntBms::Status decoded;
    const AntBms::FrameResult result = AntBms::decode(frame, CELL_COUNT, decoded);

    printRawFrame(frame);

    switch (result)
    {
    case AntBms::FrameResult::Ok:
        if (!SUPPORTS_NEW_COMMANDS)
        {
            // Derive power as volts * amps: (0.1 V * 0.1 A) / 100 = W
            decoded.powerWatts = ((int32_t)decoded.totalVoltageDeciVolts * decoded.currentDeciAmps) / 100;
        }
        _status = decoded;
        _haveStatus = true;
        _statusMillis = millis();
        _counters.bmsValidFrames++;

        // Invert LED
        digitalWrite(LED_BUILTIN, digitalRead(LED_BUILTIN) == LOW ? HIGH : LOW);

        printStatus(_status);
        break;

    case AntBms::FrameResult::BadChecksum:
        _counters.bmsBadChecksum++;
        LOG_INFO("BMS: frame rejected, checksum 0x%04X expected 0x%04X\r\n",
            AntBms::frameChecksum(frame), AntBms::calculateChecksum(frame));
        queueMqttEvent(EVENT_BMS_FAILED_CHECKSUM, "{\"frameChecksum\":%u,\"calculatedChecksum\":%u}",
            AntBms::frameChecksum(frame), AntBms::calculateChecksum(frame));
        break;

    case AntBms::FrameResult::BadCellCount:
        _counters.bmsBadCellCount++;
        LOG_ERROR("BMS: frame rejected, reports %u cells but CELL_COUNT is %d\r\n", frame[123], CELL_COUNT);
        queueMqttEvent(EVENT_BMS_BAD_CELL_COUNT, "{\"cellsReported\":%u,\"cellsExpected\":%d}", frame[123], CELL_COUNT);
        break;

    case AntBms::FrameResult::BadHeader:
        // Can't happen, the parser only completes frames with a good header
        break;
    }
}


/*
requestBmsStatus()

Asks the BMS for a status frame.  The reply is picked up by serviceBmsUart() as it arrives.
*/
void requestBmsStatus()
{
#if USE_FIXED_MESSAGE_FOR_DEBUGGING
    for (size_t i = 0; i < sizeof(TEST_FRAME); i++)
    {
        handleBmsByte(TEST_FRAME[i]);
    }
#else
    if (BMS_SEND_REQUESTS)
    {
        // 6 bytes fit in the UART hardware FIFO, so this returns immediately
        _bms.write(AntBms::REQUEST_COMMAND, sizeof(AntBms::REQUEST_COMMAND));
    }
#endif
}


void printRawFrame(const uint8_t* frame)
{
#if LOG_LEVEL >= LOG_LEVEL_DEBUG
    Serial.print("BMS raw:");
    for (size_t i = 0; i < AntBms::FRAME_LENGTH; i++)
    {
        Serial.printf(" %02X", frame[i]);
    }
    Serial.print("\r\n");
#else
    (void)frame;
#endif
}


/*
printStatus()

Nicely prints the results from the BMS to the serial port (LOG_LEVEL_DEBUG only)
*/
void printStatus(const AntBms::Status& s)
{
#if LOG_LEVEL >= LOG_LEVEL_DEBUG
    Serial.printf("--- BMS Status ---\r\n");
    Serial.printf("totalVoltage = %.1f V\r\n", s.totalVoltageDeciVolts / 10.0f);
    Serial.printf("current = %.1f A (as reported by the ANT BMS)\r\n", s.currentDeciAmps / 10.0f);
    Serial.printf("power = %" PRId32 " W\r\n", s.powerWatts);
    Serial.printf("soc = %u %%\r\n", s.soc);
    Serial.printf("cells = %u\r\n", s.cells);
    for (size_t i = 0; i < s.cells; i++)
    {
        Serial.printf("cellVoltage%u = %.3f V\r\n", (unsigned)(i + 1), s.cellMillivolts[i] / 1000.0f);
    }
    Serial.printf("maxCellVoltage = %.3f V (cell %u)\r\n", s.maxCellMillivolts / 1000.0f, s.cellWithHighestVoltage);
    Serial.printf("minCellVoltage = %.3f V (cell %u)\r\n", s.minCellMillivolts / 1000.0f, s.cellWithLowestVoltage);
    Serial.printf("deltaCellVoltage = %.3f V\r\n", (s.maxCellMillivolts - s.minCellMillivolts) / 1000.0f);
    Serial.printf("averageCellVoltage = %.3f V\r\n", s.averageCellMillivolts / 1000.0f);
    Serial.printf("totalBatteryCapacitySetting = %.3f Ah\r\n", s.totalCapacityMicroAmpHours / 1000000.0);
    Serial.printf("capacityRemaining = %.3f Ah\r\n", s.capacityRemainingMicroAmpHours / 1000000.0);
    Serial.printf("batteryCycleCapacity = %.3f Ah\r\n", s.cycleCapacityMilliAmpHours / 1000.0);
    Serial.printf("totalRuntime = %" PRIu32 " s\r\n", s.uptimeSeconds);
    Serial.printf("temperatures (MOSFET, balancer, 1-4) = %d, %d, %d, %d, %d, %d C\r\n",
        s.temperatures[0], s.temperatures[1], s.temperatures[2], s.temperatures[3], s.temperatures[4], s.temperatures[5]);
    Serial.printf("chargeMosfetStatus = %u (%s)\r\n", s.chargeMosfetStatus, AntBms::chargeMosfetStatusText(s.chargeMosfetStatus));
    Serial.printf("dischargeMosfetStatus = %u (%s)\r\n", s.dischargeMosfetStatus, AntBms::dischargeMosfetStatusText(s.dischargeMosfetStatus));
    Serial.printf("balancerStatus = %u (%s)\r\n", s.balancerStatus, AntBms::balancerStatusText(s.balancerStatus));
    Serial.printf("Frames valid/badChecksum/badCellCount/partial = %" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 ", bytes discarded %" PRIu32 "\r\n",
        _counters.bmsValidFrames, _counters.bmsBadChecksum, _counters.bmsBadCellCount, _counters.bmsPartialFrames, _parser.discardedBytes());
    Serial.printf("--- End BMS Status ---\r\n");
#else
    (void)s;
#endif
}





/*
canInit()

(Re)initialises the MCP2515: 500 kbps, 8 MHz crystal, receive everything, one shot mode as configured, normal mode.
*/
bool canInit()
{
    uint8_t result = CAN0.begin(MCP_ANY, CAN_500KBPS, MCP_8MHZ);
    if (result != CAN_OK)
    {
        LOG_ERROR("MCP2515: initialisation failed (%s)\r\n", canResultText(result));
        return false;
    }

    result = CAN_ONE_SHOT_MODE ? CAN0.enOneShotTX() : CAN0.disOneShotTX();
    if (result != CAN_OK)
    {
        LOG_ERROR("MCP2515: couldn't set one shot mode\r\n");
        return false;
    }

    // Set NORMAL mode, we are in loopback mode by default.
    result = CAN0.setMode(MCP_NORMAL);
    if (result != MCP2515_OK)
    {
        LOG_ERROR("MCP2515: couldn't enter normal mode\r\n");
        return false;
    }

    LOG_INFO("MCP2515: initialised\r\n");
    return true;
}


/*
canSendCycle()

Sends the full set of CAN frames from the latest BMS status, as long as that status is fresh.
*/
void canSendCycle()
{
    if (!_haveStatus)
    {
        LOG_INFO("CAN: waiting for the first valid BMS frame, nothing sent\r\n");
        return;
    }

    const uint32_t age = millis() - _statusMillis;
    if (age > BMS_STALE_TIMEOUT)
    {
        _counters.canCyclesSkippedStale++;
        LOG_ERROR("CAN: BMS data is %" PRIu32 " ms old, nothing sent so the inverter fails safe\r\n", age);
        return;
    }

    PylonCan::Frame frames[PylonCan::FRAME_COUNT];
    const size_t frameCount = PylonCan::buildFrames(_status, CAN_SETTINGS, frames);

    size_t sent = 0;
    for (size_t i = 0; i < frameCount; i++)
    {
        const PylonCan::Frame& f = frames[i];
        const uint8_t result = canSendFrame(f);

        LOG_DEBUG("CAN TX 0x%03" PRIX32 " [%u] %02X %02X %02X %02X %02X %02X %02X %02X %s\r\n",
            f.id, f.len, f.data[0], f.data[1], f.data[2], f.data[3], f.data[4], f.data[5], f.data[6], f.data[7],
            canResultText(result));

        if (result == CAN_OK)
        {
            sent++;
        }
        else
        {
            _counters.canFramesFailed++;
            LOG_ERROR("CAN: frame 0x%03" PRIX32 " failed after %d attempts (%s)\r\n", f.id, CAN_SEND_ATTEMPTS, canResultText(result));
            queueMqttEvent(EVENT_CAN_FAIL_SEND, "{\"id\":\"0x%03" PRIX32 "\",\"canResult\":%u}", f.id, result);
        }
    }

    if (sent == frameCount)
    {
        _counters.canCyclesOk++;
    }
    else
    {
        _counters.canCyclesFailed++;
    }

    LOG_INFO("CAN %u/%u sent | %.1fV %.1fA %u%% | cells %.3f-%.3fV | %.1fC | BMS age %" PRIu32 "ms\r\n",
        (unsigned)sent, (unsigned)frameCount,
        _status.totalVoltageDeciVolts / 10.0f,
        PylonCan::batteryCurrentDeciAmps(_status, CAN_SETTINGS) / 10.0f,
        _status.soc,
        _status.minCellMillivolts / 1000.0f, _status.maxCellMillivolts / 1000.0f,
        PylonCan::batteryTemperatureDeciCelsius(_status, CAN_SETTINGS.profile) / 10.0f,
        age);
}


/*
canSendFrame()

Sends one frame, retrying up to CAN_SEND_ATTEMPTS times.

In one shot mode the MCP_CAN library reports CAN_OK as soon as the MCP2515 has finished its single
attempt, whether or not that attempt succeeded.  So after each send we read the transmit buffer's
control register ourselves to see whether it was aborted, lost arbitration or hit a bus error (e.g. no ACK).
*/
uint8_t canSendFrame(const PylonCan::Frame& frame)
{
    static const uint8_t TXB_CTRL[3] = { MCP_TXB0CTRL, MCP_TXB1CTRL, MCP_TXB2CTRL };

    uint8_t data[8];
    memcpy(data, frame.data, sizeof(data));

    uint8_t result = CAN_FAIL;
    for (uint8_t attempt = 1; attempt <= CAN_SEND_ATTEMPTS; attempt++)
    {
        const int8_t buffer = canPrepareTxBuffer();

        result = CAN0.sendMsgBuf(frame.id, 0, frame.len, data);

        if (result == CAN_OK && buffer >= 0)
        {
            const uint8_t ctrl = mcpReadRegister(TXB_CTRL[buffer]);
            if (ctrl & (MCP2515_TXB_ABTF | MCP2515_TXB_MLOA | MCP2515_TXB_TXERR))
            {
                result = CAN_FAILTX;
            }
        }

        if (result == CAN_OK)
        {
            return CAN_OK;
        }

        LOG_DEBUG("CAN: 0x%03" PRIX32 " attempt %u failed (%s)\r\n", frame.id, attempt, canResultText(result));
    }

    return result;
}


/*
canPrepareTxBuffer()

Cancels any transmit buffer still pending from an earlier timed out send (so stale frames are never
sent late) and returns the index of the buffer the MCP_CAN library will use next, or -1 if none is free.
*/
int8_t canPrepareTxBuffer()
{
    static const uint8_t TXB_CTRL[3] = { MCP_TXB0CTRL, MCP_TXB1CTRL, MCP_TXB2CTRL };

    for (uint8_t i = 0; i < 3; i++)
    {
        if (mcpReadRegister(TXB_CTRL[i]) & MCP2515_TXB_TXREQ)
        {
            // Clearing TXREQ requests an abort of just this buffer
            mcpBitModify(TXB_CTRL[i], MCP2515_TXB_TXREQ, 0);
        }
    }

    // The library picks the first buffer without TXREQ set
    for (uint8_t i = 0; i < 3; i++)
    {
        if ((mcpReadRegister(TXB_CTRL[i]) & MCP2515_TXB_TXREQ) == 0)
        {
            return (int8_t)i;
        }
    }
    return -1;
}


/*
canHealthCheck()

Makes sure the MCP2515 is still in normal mode with the right settings (it could have been reset by a
power glitch, for example), re-initialising it if not.  Also reports error counters and the inverter heartbeat.
*/
void canHealthCheck()
{
    const uint8_t canstat = mcpReadRegister(MCP2515_REG_CANSTAT);
    const uint8_t canctrl = mcpReadRegister(MCP2515_REG_CANCTRL);
    const bool modeOk = (canstat & MODE_MASK) == MCP_NORMAL;
    const bool oneShotOk = ((canctrl & MODE_ONESHOT) != 0) == CAN_ONE_SHOT_MODE;

    if (!modeOk || !oneShotOk)
    {
        _counters.canReinitialisations++;
        LOG_ERROR("MCP2515: unexpected state (CANSTAT 0x%02X, CANCTRL 0x%02X), re-initialising\r\n", canstat, canctrl);
        canInit();
        return;
    }

    const uint8_t tec = CAN0.errorCountTX();
    const uint8_t rec = CAN0.errorCountRX();
    const uint8_t eflg = CAN0.getError();
    if (tec > 0 || rec > 0 || eflg != 0)
    {
        LOG_INFO("CAN: error counters TX %u, RX %u, flags 0x%02X\r\n", tec, rec, eflg);
    }
    if (tec > 0)
    {
        queueMqttEvent(EVENT_CAN_TX_ERROR_COUNT, "{\"txErrorCount\":%u}", tec);
    }

    if (_counters.inverterHeartbeats == 0)
    {
        LOG_INFO("CAN: no inverter heartbeat (0x305) seen yet\r\n");
    }
    else if ((uint32_t)(millis() - _counters.lastInverterHeartbeatMillis) > CAN_HEALTH_CHECK_INTERVAL)
    {
        LOG_INFO("CAN: last inverter heartbeat (0x305) %" PRIu32 " ms ago\r\n", (uint32_t)(millis() - _counters.lastInverterHeartbeatMillis));
    }
}


/*
checkReceiveMCPCAN()

Consumes incoming messages from the inverter.  We don't act on them, other than noting the
inverter's heartbeat; with LOG_LEVEL_DEBUG they are printed for reference.
*/
void checkReceiveMCPCAN()
{
    // Bounded, so a chatty bus can't hold up the loop
    for (uint8_t i = 0; i < 16 && CAN0.checkReceive() == CAN_MSGAVAIL; i++)
    {
        INT32U rxId;
        INT8U ext;
        INT8U len;
        INT8U rxBuf[8];

        const uint8_t result = CAN0.readMsgBuf(&rxId, &ext, &len, rxBuf);
        if (result != CAN_OK)
        {
            LOG_ERROR("CAN: read failed (%s)\r\n", canResultText(result));
            return;
        }

        const bool remoteRequest = (rxId & 0x40000000) != 0;
        const uint32_t id = rxId & 0x1FFFFFFF;

        if (id == PylonCan::ID_INVERTER_HEARTBEAT && !ext)
        {
            _counters.inverterHeartbeats++;
            _counters.lastInverterHeartbeatMillis = millis();
        }

#if LOG_LEVEL >= LOG_LEVEL_DEBUG
        Serial.printf("CAN RX 0x%03" PRIX32 " %s [%u]", id, ext ? "Extended" : "Standard", len);
        if (remoteRequest)
        {
            Serial.print(" REMOTE REQUEST FRAME");
        }
        else
        {
            for (uint8_t b = 0; b < len && b < 8; b++)
            {
                Serial.printf(" %02X", rxBuf[b]);
            }
        }
        Serial.print("\r\n");
#else
        (void)remoteRequest;
#endif
    }
}


/*
canResultText()

Description of an MCP_CAN library return code.
*/
const char* canResultText(uint8_t canResult)
{
    switch (canResult)
    {
    case CAN_OK: return "CAN_OK";
    case CAN_FAILINIT: return "CAN_FAILINIT";
    case CAN_FAILTX: return "CAN_FAILTX";
    case CAN_MSGAVAIL: return "CAN_MSGAVAIL";
    case CAN_NOMSG: return "CAN_NOMSG";
    case CAN_CTRLERROR: return "CAN_CTRLERROR";
    case CAN_GETTXBFTIMEOUT: return "CAN_GETTXBFTIMEOUT";
    case CAN_SENDMSGTIMEOUT: return "CAN_SENDMSGTIMEOUT";
    case CAN_FAIL: return "CAN_FAIL";
    }
    return "UNKNOWN";
}


/*
mcpReadRegister() / mcpBitModify()

Direct MCP2515 register access over SPI, matching the MCP_CAN library's own SPI settings.
Used only for status the library doesn't expose.
*/
uint8_t mcpReadRegister(uint8_t address)
{
    SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
    digitalWrite(MCP2515_CS, LOW);
    SPI.transfer(MCP2515_SPI_READ);
    SPI.transfer(address);
    const uint8_t value = SPI.transfer(0x00);
    digitalWrite(MCP2515_CS, HIGH);
    SPI.endTransaction();
    return value;
}


void mcpBitModify(uint8_t address, uint8_t mask, uint8_t value)
{
    SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
    digitalWrite(MCP2515_CS, LOW);
    SPI.transfer(MCP2515_SPI_BIT_MODIFY);
    SPI.transfer(address);
    SPI.transfer(mask);
    SPI.transfer(value);
    digitalWrite(MCP2515_CS, HIGH);
    SPI.endTransaction();
}





/*
queueMqttEvent()

Records an error event to be published to MQTT from the main loop (never from inside the BMS or CAN code).
Only the latest event of each type is kept.  Does nothing if WiFi/MQTT isn't in use.
*/
void queueMqttEvent(MqttEvent event, const char* format, ...)
{
#ifdef USE_WIFI_AND_MQTT
    va_list args;
    va_start(args, format);
    vsnprintf(_events[event].payload, sizeof(_events[event].payload), format, args);
    va_end(args);
    _events[event].pending = true;
#else
    (void)event;
    (void)format;
#endif
}


#ifdef USE_WIFI_AND_MQTT
/*
wifiService()

Starts the WiFi connection, and retries now and again if it isn't connected.  Never waits for it.
*/
void wifiService()
{
    static uint32_t lastBegin = 0;
    static bool begun = false;

    if (WiFi.status() == WL_CONNECTED)
    {
        return;
    }

    if (!begun || (uint32_t)(millis() - lastBegin) >= WIFI_RECONNECT_INTERVAL)
    {
        if (begun)
        {
            WiFi.disconnect();
        }
        LOG_INFO("WiFi: connecting to %s\r\n", WIFI_SSID);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        begun = true;
        lastBegin = millis();
    }
}


/*
mqttService()

Keeps MQTT connected (an attempt at most every MQTT_RECONNECT_INTERVAL), then publishes at most one
message per call: queued error events first, then the periodic details.
*/
void mqttService()
{
    static uint32_t lastConnectAttempt = 0;
    static bool attempted = false;
    static uint32_t lastDetails = 0;
    char topic[100];

    if (WiFi.status() != WL_CONNECTED)
    {
        return;
    }

    if (!_mqtt.connected())
    {
        if (attempted && (uint32_t)(millis() - lastConnectAttempt) < MQTT_RECONNECT_INTERVAL)
        {
            return;
        }
        attempted = true;
        lastConnectAttempt = millis();

        const char* username = strlen(MQTT_USERNAME) > 0 ? MQTT_USERNAME : nullptr;
        const char* password = strlen(MQTT_PASSWORD) > 0 ? MQTT_PASSWORD : nullptr;

        esp_task_wdt_reset();
        if (_mqtt.connect(DEVICE_NAME, username, password))
        {
            LOG_INFO("MQTT: connected, IP %s\r\n", WiFi.localIP().toString().c_str());
        }
        else
        {
            LOG_INFO("MQTT: connect failed, state %d\r\n", _mqtt.state());
        }
        return;
    }

    _mqtt.loop();

    for (uint8_t i = 0; i < EVENT_COUNT; i++)
    {
        if (_events[i].pending)
        {
            _events[i].pending = false;
            snprintf(topic, sizeof(topic), "%s%s", DEVICE_NAME, EVENT_TOPICS[i]);
            _mqtt.publish(topic, _events[i].payload);
            return;
        }
    }

    if (_haveStatus && checkTimer(&lastDetails, MQTT_SEND_INTERVAL))
    {
        publishDetails();
    }
}


/*
publishDetails()

Publishes every reading from the BMS, plus our counters, as JSON.
*/
void publishDetails()
{
    const AntBms::Status& s = _status;

    payloadBegin();
    payloadAppend("{");
    payloadAppend("\"rawTotalVoltage\":%u,", s.totalVoltageDeciVolts);
    payloadAppend("\"rawCurrent\":%" PRId32 ",", s.currentDeciAmps);
    payloadAppend("\"rawSoc\":%u,", s.soc);
    payloadAppend("\"rawTemperatureMosfet\":%d,", s.temperatures[AntBms::TEMPERATURE_MOSFET]);
    payloadAppend("\"rawMaxCellVoltage\":%u,", s.maxCellMillivolts);
    payloadAppend("\"rawMinCellVoltage\":%u,", s.minCellMillivolts);
    payloadAppend("\"totalVoltage\":%.1f,", s.totalVoltageDeciVolts / 10.0f);
    payloadAppend("\"cells\":%u,", s.cells);
    for (size_t i = 0; i < s.cells; i++)
    {
        payloadAppend("\"cellVoltage%u\":%.3f,", (unsigned)(i + 1), s.cellMillivolts[i] / 1000.0f);
    }
    payloadAppend("\"current\":%.1f,", s.currentDeciAmps / 10.0f);
    payloadAppend("\"soc\":%u,", s.soc);
    payloadAppend("\"totalBatteryCapacitySetting\":%.3f,", s.totalCapacityMicroAmpHours / 1000000.0);
    payloadAppend("\"capacityRemaining\":%.3f,", s.capacityRemainingMicroAmpHours / 1000000.0);
    payloadAppend("\"batteryCycleCapacity\":%.3f,", s.cycleCapacityMilliAmpHours / 1000.0);
    payloadAppend("\"totalRuntime\":%" PRIu32 ",", s.uptimeSeconds);
    payloadAppend("\"temperatures1Mosfet\":%d,", s.temperatures[AntBms::TEMPERATURE_MOSFET]);
    payloadAppend("\"temperatures2Balancer\":%d,", s.temperatures[AntBms::TEMPERATURE_BALANCER]);
    payloadAppend("\"temperatures3Sensor1\":%d,", s.temperatures[AntBms::TEMPERATURE_SENSOR_1]);
    payloadAppend("\"temperatures4Sensor2\":%d,", s.temperatures[AntBms::TEMPERATURE_SENSOR_2]);
    payloadAppend("\"temperatures5Sensor3\":%d,", s.temperatures[AntBms::TEMPERATURE_SENSOR_3]);
    payloadAppend("\"temperatures6Sensor4\":%d,", s.temperatures[AntBms::TEMPERATURE_SENSOR_4]);
    payloadAppend("\"chargeMosfetStatus\":%u,", s.chargeMosfetStatus);
    payloadAppend("\"chargeMosfetStatusText\":\"%s\",", AntBms::chargeMosfetStatusText(s.chargeMosfetStatus));
    payloadAppend("\"chargingSwitch\":%d,", s.chargeMosfetStatus == AntBms::MOSFET_STATUS_ON);
    payloadAppend("\"dischargeMosfetStatus\":%u,", s.dischargeMosfetStatus);
    payloadAppend("\"dischargeMosfetStatusText\":\"%s\",", AntBms::dischargeMosfetStatusText(s.dischargeMosfetStatus));
    payloadAppend("\"dischargingSwitch\":%d,", s.dischargeMosfetStatus == AntBms::MOSFET_STATUS_ON);
    payloadAppend("\"balancerStatus\":%u,", s.balancerStatus);
    payloadAppend("\"balancerStatusText\":\"%s\",", AntBms::balancerStatusText(s.balancerStatus));
    payloadAppend("\"balancerSwitch\":%d,", s.balancerStatus == AntBms::BALANCER_STATUS_BALANCING);
    payloadAppend("\"power\":%" PRId32 ",", s.powerWatts);
    payloadAppend("\"cellWithHighestVoltage\":%u,", s.cellWithHighestVoltage);
    payloadAppend("\"maxCellVoltage\":%.3f,", s.maxCellMillivolts / 1000.0f);
    payloadAppend("\"cellWithLowestVoltage\":%u,", s.cellWithLowestVoltage);
    payloadAppend("\"minCellVoltage\":%.3f,", s.minCellMillivolts / 1000.0f);
    payloadAppend("\"deltaCellVoltage\":%.3f,", (s.maxCellMillivolts - s.minCellMillivolts) / 1000.0f);
    payloadAppend("\"averageCellVoltage\":%.3f,", s.averageCellMillivolts / 1000.0f);
    payloadAppend("\"batteryStrings\":%u,", s.cells);
    payloadAppend("\"canCurrent\":%.1f,", PylonCan::batteryCurrentDeciAmps(s, CAN_SETTINGS) / 10.0f);
    payloadAppend("\"canTemperature\":%.1f,", PylonCan::batteryTemperatureDeciCelsius(s, CAN_SETTINGS.profile) / 10.0f);
    payloadAppend("\"canProfile\":\"%s\",", PylonCan::profileName(CAN_SETTINGS.profile));
    payloadAppend("\"bmsDataAgeMs\":%" PRIu32 ",", (uint32_t)(millis() - _statusMillis));
    payloadAppend("\"_bmsValidResponseCounter\":%" PRIu32 ",", _counters.bmsValidFrames);
    payloadAppend("\"_bmsInvalidResponseCounter\":%" PRIu32 ",", _counters.bmsBadChecksum + _counters.bmsBadCellCount + _counters.bmsPartialFrames);
    payloadAppend("\"_bmsBadChecksumCounter\":%" PRIu32 ",", _counters.bmsBadChecksum);
    payloadAppend("\"_bmsBadCellCountCounter\":%" PRIu32 ",", _counters.bmsBadCellCount);
    payloadAppend("\"_bmsPartialFrameCounter\":%" PRIu32 ",", _counters.bmsPartialFrames);
    payloadAppend("\"_bmsDiscardedBytes\":%" PRIu32 ",", _parser.discardedBytes());
    payloadAppend("\"_canSuccessCounter\":%" PRIu32 ",", _counters.canCyclesOk);
    payloadAppend("\"_canFailureCounter\":%" PRIu32 ",", _counters.canCyclesFailed);
    payloadAppend("\"_canFramesFailedCounter\":%" PRIu32 ",", _counters.canFramesFailed);
    payloadAppend("\"_canSkippedStaleCounter\":%" PRIu32 ",", _counters.canCyclesSkippedStale);
    payloadAppend("\"_canReinitialisations\":%" PRIu32 ",", _counters.canReinitialisations);
    payloadAppend("\"_inverterHeartbeats\":%" PRIu32 ",", _counters.inverterHeartbeats);
    payloadAppend("\"_uptimeSeconds\":%" PRIu32 "}", (uint32_t)(millis() / 1000));

    char topic[100];
    snprintf(topic, sizeof(topic), "%s%s", DEVICE_NAME, MQTT_BMS_DETAILS);

    if (_payloadOverflow)
    {
        payloadBegin();
        payloadAppend("{\"mqttError\":\"Payload exceeds %d bytes, increase MQTT_PAYLOAD_SIZE\"}", MQTT_PAYLOAD_SIZE - 1);
    }

    if (!_mqtt.publish(topic, _mqttPayload))
    {
        LOG_INFO("MQTT: publish to %s failed\r\n", topic);
    }
}


void payloadBegin()
{
    _payloadLength = 0;
    _payloadOverflow = false;
    _mqttPayload[0] = '\0';
}


/*
payloadAppend()

printf-style append to the MQTT payload buffer.  Sets _payloadOverflow (and stops appending) if it won't fit.
*/
void payloadAppend(const char* format, ...)
{
    if (_payloadOverflow)
    {
        return;
    }

    const size_t remaining = sizeof(_mqttPayload) - _payloadLength;
    va_list args;
    va_start(args, format);
    const int written = vsnprintf(_mqttPayload + _payloadLength, remaining, format, args);
    va_end(args);

    if (written < 0 || (size_t)written >= remaining)
    {
        _payloadOverflow = true;
        _mqttPayload[_payloadLength] = '\0';
        return;
    }
    _payloadLength += (size_t)written;
}
#endif
