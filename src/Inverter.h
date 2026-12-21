/*
Inverter.h - finds the inverter on RS485 and keeps a snapshot of headline values for the panel.

On boot the baud rate is found by reading HEALTH_CHECK_REGISTER at the common rates (or the fixed
INVERTER_BAUD_RATE).  Snapshot reads go through the bus, so they share its cache with Modbus TCP
clients.  READ ONLY.

PROVISIONAL: the registers and scaling come from the old Sofar2mqtt (ME3000SP) and haven't been
checked against Sofar's documents or the inverter yet - see CLAUDE.md, "Register survey".
*/
#pragma once

#include <Arduino.h>

namespace inverter
{
	struct Snapshot
	{
		bool valid = false;
		uint32_t takenAt = 0;		// millis()
		uint16_t runState = 0;		// 0x0200
		uint16_t socPercent = 0;	// 0x0210
		int32_t batteryWatts = 0;	// 0x020D, x10 - sign convention to confirm
		int32_t gridWatts = 0;		// 0x0212, x10 - sign convention to confirm
		int32_t loadWatts = 0;		// 0x0213, x10
		int32_t solarWatts = 0;		// 0x0215, x10
	};

	void begin();
	void loop();

	bool online();
	const char* serialNumber();		// Empty: the Sofar serial registers aren't known yet
	const char* statusText();		// What the link is doing / last error, for the display
	const Snapshot& snapshot();
	const char* runStateName(uint16_t state);
	void flashLed();
}
