/*
Settings.h - user preferences stored in the ESP32's flash (NVS), edited from the front panel.
*/
#pragma once

#include <Arduino.h>
#include "config.h"
#include "TimeZones.h"

// One battery period: a daily window (local time) when the box charges or discharges.
//   Charge:    charge at `watts` until the battery reaches `soc`%, then hold it (standby: the house
//              runs from the grid, the battery doesn't discharge) until the window ends.
//   Discharge: discharge at `watts` until the battery is down to `soc`%, then hold it there.
// The window is [start, end); it may cross midnight; start == end means never.
struct Period
{
	bool enabled = false;
	uint16_t start = 0;			// Minutes since midnight
	uint16_t end = 0;
	uint16_t watts = 0;			// 0-settings::maxWatts()
	uint8_t soc = 100;			// Charge: stop at.  Discharge: stop at (floor).
};

constexpr uint8_t PERIODS = 5;	// Of each kind

struct Settings
{
	uint16_t screenTimeoutSeconds = 120;	// 0 = never sleep
	// The battery schedule's time zone: a name from TimeZones.cpp.  UTC never changes; in a zone
	// with summer time (Europe/London...) the periods follow the local clock, so moving them when
	// the clocks change (00:30 UTC = 01:30 BST) is up to the user.
	char timeZone[timezones::NAME_SIZE] = CLOCK_TIMEZONE;
	// Which Sofar this box is on (sofar::Model): 0 ME3000SP (tested), 1 HYD-ES, 2 HYD EP/KTL (both
	// from Igor Ybema's Sofar2mqtt, untested here).  SofarRTU2TCP > Inverter.
	uint8_t model = 0;
	bool relayFitted = false;			// A CT relay is wired to PIN_CT_RELAY on this box (SofarRTU2TCP > CT relay > Fitted)
	bool ctRelay = false;				// The relay: high = CT cut (+ battery standby if relayStandby)

	// WiFi, set from the panel or web panel (Net.cpp).  An empty SSID means the network built in
	// from secrets.h.  Only written once a new network has been joined successfully.
	char deviceName[32] = DEVICE_NAME;	// Hostname / mDNS name / OTA name
	char wifiSsid[33] = "";
	char wifiPassword[65] = "";

	// Pass Modbus TCP writes on to the inverter (0x1200-0x1215 only - config.h).  Applies at once.
	bool modbusTcpWrites = MODBUS_TCP_ALLOW_WRITES;

	// Battery control (Control.h).  Off: the box sends the inverter nothing.
	bool control = false;
	// Box-wide limits (the ME3000SP keeps no charge ceiling the box can use, so the box keeps them):
	// nothing the box asks for charges above maxSoc or discharges below minSoc, and in Auto it
	// stops the inverter going past them (Control.h, "guard").
	uint8_t maxSoc = 100;
	uint8_t minSoc = 20;			// His ME3000SP stops at 20% itself (depth of discharge 80%, 0x10B9)
	uint8_t floorAction = 0;		// At a discharge floor: 0 hold in standby, 1 back to Auto (guarded)
	bool relayStandby = true;		// CT relay on = battery standby, off = back to the schedule (old sketch)
	// Economy 7 as the old Node-RED flow did it (00:35-07:25, 2000 W, to 100%), widened to the
	// 00:30-07:30 window.  The others start off.
	// The others start off (00:00-00:00 = never, until a time is set).
	Period charge[PERIODS] = { { true, 30, 450, 2000, 100 }, { false, 0, 0, 2000, 100 }, { false, 0, 0, 2000, 100 },
							   { false, 0, 0, 2000, 100 }, { false, 0, 0, 2000, 100 } };
	Period discharge[PERIODS] = { { false, 0, 0, 3000, 20 }, { false, 0, 0, 3000, 20 }, { false, 0, 0, 3000, 20 },
								  { false, 0, 0, 3000, 20 }, { false, 0, 0, 3000, 20 } };
};

namespace settings
{
	void begin();
	Settings& get();
	void save();		// Validates, then writes anything that changed
	bool validDeviceName(const char* name);	// Usable as a hostname
	void validatePeriod(Period& p);			// Clamp to the allowed ranges
	uint16_t maxWatts();					// Charge/discharge limit for the inverter model
}
