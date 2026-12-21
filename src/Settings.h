/*
Settings.h - user preferences stored in the ESP32's flash (NVS), edited from the front panel.
*/
#pragma once

#include <Arduino.h>
#include "config.h"
#include "TimeZones.h"

struct Settings
{
	uint16_t screenTimeoutSeconds = 120;	// 0 = never sleep
	char timeZone[timezones::NAME_SIZE] = CLOCK_TIMEZONE;	// A name from TimeZones.cpp (for the coming schedule)
	bool ctRelay = false;				// The CT-switching relay (PIN_CT_RELAY), from the old Sofar2mqtt

	// WiFi, set from the panel or web panel (Net.cpp).  An empty SSID means the network built in
	// from secrets.h.  Only written once a new network has been joined successfully.
	char deviceName[32] = DEVICE_NAME;	// Hostname / mDNS name / OTA name
	char wifiSsid[33] = "";
	char wifiPassword[65] = "";

	// Connections (defaults from config.h).  Ethernet and Modbus TCP mode apply after a restart;
	// cloud and writes apply straight away.
	bool ethernet = ENABLE_ETHERNET_BRIDGE;		// Run the W5500 bridge at all
	bool cloud = true;							// Let the inverter out to the internet (NAT)
	uint8_t modbusTcpMode = static_cast<uint8_t>(MODBUS_TCP_MODE);	// ModbusTcpMode
	bool modbusTcpWrites = MODBUS_TCP_ALLOW_WRITES;
};

namespace settings
{
	void begin();
	Settings& get();
	void save();		// Validates, then writes anything that changed
	bool validDeviceName(const char* name);	// Usable as a hostname
}
