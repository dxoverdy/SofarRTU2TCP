/*
pins.h - GPIO assignments for ESP-WROOM-32 boards (AlphaRTU2TCP's, less the W5500, plus PIN_CT_RELAY).  The same GPIOs work on both:
	ESP32 DevKit V1, 30-pin (DOIT)     - docs/pinout-30pin.svg
	ESP32 DevKitC style, 38-pin        - docs/pinout-38pin.svg  (adds GPIO0 and the flash pins 6-11,
	                                     none of which are usable here)

Strapping pins (read at power-on to decide how the chip starts):
	GPIO0   boot mode (BOOT button)                         - not used
	GPIO2   must be low/floating to enter download mode     - on-board LED only (has a pull-down)
	GPIO5   SDIO timing, must be high at boot               - not used
	GPIO12  flash voltage: HIGH at boot selects 1.8V flash   - SET key: a plain switch to GND, so it is
	        and the board will not start                      never high at boot.  Never put anything
	                                                          with a pull-up resistor on it.
	GPIO15  LOW at boot silences the boot log                - Back key: holding it at power-on only
	                                                          hides the boot log
The internal pull-ups on GPIO12/15 are only switched on by the firmware, after the pins are read.
GPIO1/3 are the USB serial port.  GPIO34/35/36/39 are input-only and have NO internal pull-ups.

Spare: GPIO5, 13, 18, 19, 23 (AlphaRTU2TCP's W5500 pins); GPIO34, 35, 36 (VP), 39 (VN) - input only.
*/
#pragma once

#include <stdint.h>

// RS485 transceiver on UART2.  DE/RE is driven even if the module is the auto-direction type
// (where it is simply left unconnected).
constexpr int PIN_RS485_RX = 16;		// RX2  <- transceiver RO / TXD
constexpr int PIN_RS485_TX = 17;		// TX2  -> transceiver DI / RXD
constexpr int PIN_RS485_DE_RE = 33;		// High = transmit
constexpr uint8_t RS485_UART_NUM = 2;

// I2C: SH1106G 1.3" 128x64 OLED (4-pin, no reset line)
constexpr int PIN_I2C_SDA = 21;
constexpr int PIN_I2C_SCL = 22;
constexpr int8_t PIN_OLED_RESET = -1;

// Navigation module (5-way joystick + SET + RST, plain switches to COM).  COM goes to GND.
// Every key uses the ESP32's internal pull-up: no resistors needed.  Use a module with no VCC pin
// and no resistors of its own - a pull-up on GPIO12 stops the board starting.
// The module's RST button is used as Back - do NOT wire it to the ESP32's EN pin.
constexpr int PIN_KEY_UP = 32;
constexpr int PIN_KEY_DOWN = 25;
constexpr int PIN_KEY_LEFT = 26;
constexpr int PIN_KEY_RIGHT = 27;
constexpr int PIN_KEY_MID = 14;
constexpr int PIN_KEY_SET = 12;			// Strapping pin: switch to GND only (see above)
constexpr int PIN_KEY_BACK = 15;		// Strapping pin: switch to GND only (module's RST button)

// On-board blue LED, active HIGH (DevKit V1; many 38-pin boards have only a power LED)
constexpr int PIN_STATUS_LED = 2;
constexpr bool STATUS_LED_ACTIVE_HIGH = true;

// The house box's relay (the old Sofar2mqtt's): HIGH = energised = the house fed from the garage
// system, its CT cut (CtRelay.h).  Only if Settings::relayFitted.
constexpr int PIN_CT_RELAY = 4;
