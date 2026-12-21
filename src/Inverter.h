/*
Inverter.h - finds the inverter on RS485 and keeps a snapshot of its readings.

On boot the baud rate is found by reading HEALTH_CHECK_REGISTER at the common rates (or the fixed
INVERTER_BAUD_RATE).  Snapshot reads go through the bus, so they share its cache with Modbus TCP
clients.  Reads only: control is in Control.h.

The snapshot is one read of 0x0200-0x0239 (Sofar.h).  If the inverter won't answer a read that
long, it falls back to four short ones for the rest of the boot (and says so in the log).
Registers and scaling: docs/REGISTERS.md - checked against Sofar's documents and three real
ME3000SPs' configurations; to be confirmed on his dad's inverter in the register survey.
*/
#pragma once

#include <Arduino.h>

namespace inverter
{
	struct Snapshot
	{
		bool valid = false;
		uint32_t takenAt = 0;		// millis()
		uint16_t runState = 0;		// sofar::RunState
		bool fault = false;			// Any bit in the fault lists 0x0201-0x0205
		uint16_t socPercent = 0;
		int32_t batteryWatts = 0;	// + charging, - discharging
		int32_t gridWatts = 0;		// + exporting, - importing
		int32_t loadWatts = 0;
		int32_t solarWatts = 0;		// From the solar CT
		int32_t gridDeciVolts = 0;	// 2400 = 240.0 V
		int32_t batteryCentiVolts = 0;	// 5120 = 51.20 V
		int16_t batteryTemp = 0;	// deg C
		int16_t inverterTemp = 0;	// deg C
		uint16_t countdownSeconds = 0;	// Before the inverter starts working (after standby etc.)
		uint16_t importTodayCentiKwh = 0;	// 1128 = 11.28 kWh
		uint16_t exportTodayCentiKwh = 0;
	};

	void begin();
	void loop();

	bool online();
	const char* serialNumber();		// Empty: Sofar's serial registers (0x2001...) are for the survey
	const char* statusText();		// What the link is doing / last error, for the display
	const Snapshot& snapshot();
	const char* runStateName(uint16_t state);
	void refreshSoon();				// Take the next snapshot now (after a command)
	void flashLed();
}
