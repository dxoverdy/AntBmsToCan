/*
pins.h - GPIO assignments for ESP-WROOM-32 boards.  The same GPIOs work on both:
	ESP32 DevKit V1, 30-pin (DOIT)
	ESP32 DevKitC style, 38-pin      (adds GPIO0 and the flash pins 6-11, none of which are usable here)

The OLED and keypad use exactly the same GPIOs as AlphaRTU2TCP, so one panel wiring fits both projects.
Full wiring tables: docs/hardware.md.

Strapping pins (read at power-on to decide how the chip starts):
	GPIO0   boot mode (BOOT button)                         - not used
	GPIO2   must be low/floating to enter download mode     - on-board LED only (has a pull-down)
	GPIO5   SDIO timing, must be high at boot               - MCP2515 CS: idles high, which is what it wants
	GPIO12  flash voltage: HIGH at boot selects 1.8V flash  - SET key: a plain switch to GND, so it is
	        and the board will not start                      never high at boot.  Never put anything
	                                                          with a pull-up resistor on it.
	GPIO15  LOW at boot silences the boot log               - BACK key: holding it at power-on only
	                                                          hides the boot log
The internal pull-ups on GPIO12/15 are only switched on by the firmware, after the pins are read.
GPIO1/3 are the USB serial port.  GPIO34/35/36/39 are input-only and have NO internal pull-ups.

Spare: GPIO34, 35, 36 (VP), 39 (VN) (input only).  GPIO4 / GPIO33 are the TWAI pins, free when an
MCP2515 is used.
*/
#pragma once

#include <stdint.h>

// ANT BMS on UART2 at 19200 baud.  With the ANT display fitted, only RX is wired (we listen to the
// display asking); without a display, TX goes to the BMS's RX so we can ask ourselves.
constexpr int PIN_BMS_RX = 16;			// RX2 <- BMS TX
constexpr int PIN_BMS_TX = 17;			// TX2 -> BMS RX (only without the ANT display)
constexpr uint8_t BMS_UART_NUM = 2;

// MCP2515 CAN module (TJA1050 transceiver, 8MHz crystal, powered at 5V) on VSPI.
// MISO comes back at 5V: it goes through the level shifter to GPIO19.  See docs/can-hardware.md.
constexpr int PIN_CAN_SCK = 18;
constexpr int PIN_CAN_MISO = 19;		// Through the 3.3V <-> 5V level shifter
constexpr int PIN_CAN_MOSI = 23;
constexpr int PIN_CAN_CS = 5;
// The MCP2515's INT pin is not used and need not be wired.  (It used to be listed on GPIO26, which
// is now the LEFT key.)

// Or: the ESP32's own CAN controller (TWAI), with a transceiver board (TJA1051, TJA1057, SN65HVD230...)
// - setting CAN -> Controller.  The ESP32 pins are 3.3V: a transceiver with 5V logic (most boards with
// a single VCC pin) needs its RX brought down through the level shifter.  See docs/can-hardware.md.
constexpr int PIN_TWAI_TX = 4;			// -> transceiver TXD ("CAN TX" on the SN65HVD230 board, CTX on a CJMCU-1051); 10k pull-up to 3V3
constexpr int PIN_TWAI_RX = 33;			// <- transceiver RXD ("CAN RX" / CRX), through the level shifter if a 5V board

// I2C: SH1106G 1.3" 128x64 OLED (4-pin, no reset line)
constexpr int PIN_I2C_SDA = 21;
constexpr int PIN_I2C_SCL = 22;
constexpr int8_t PIN_OLED_RESET = -1;

// Navigation module (5-way joystick + SET + RST, plain switches to COM).  COM goes to GND.
// Every key uses the ESP32's internal pull-up: no resistors needed.  Use a module with no VCC pin
// and no resistors of its own - a pull-up on GPIO12 stops the board starting.
// The module's RST button is used as BACK - do NOT wire it to the ESP32's EN pin.
constexpr int PIN_KEY_UP = 32;
constexpr int PIN_KEY_DOWN = 25;
constexpr int PIN_KEY_LEFT = 26;
constexpr int PIN_KEY_RIGHT = 27;
constexpr int PIN_KEY_MID = 14;
constexpr int PIN_KEY_SET = 12;			// Strapping pin: switch to GND only (see above)
constexpr int PIN_KEY_BACK = 15;		// Strapping pin: switch to GND only (module's RST button)

// Optional "run" input (the old USE_SHORTING_PIN): when the "Enable pin" setting is on, the BMS and
// CAN only run while this pin is held at 3.3V.  Pulled down internally, so unconnected means stopped.
constexpr int PIN_RUN_ENABLE = 13;

// On-board blue LED, active HIGH (DevKit V1; many 38-pin boards have only a power LED).
// Toggles on every valid BMS frame, as it always has.
constexpr int PIN_STATUS_LED = 2;
