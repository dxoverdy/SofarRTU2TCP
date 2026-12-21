/*
CtRelay.h - the house box's relay (the old Sofar2mqtt's "set/relay/high|low" over MQTT).  High: the
house is fed from the garage system and the house inverter's CT is cut; low: the house runs on its
own system.  Only on a box with Settings::relayFitted (the garage box has none: pin held low).
Now a setting, kept in flash and applied at boot: panel (Battery > CT relay), web API
(POST /api/settings ctRelay=1/0, or /api/relay), Modbus TCP register 0xA00A.  As in the old house
sketch, relay on also puts the battery in standby and off returns it to the schedule
(Settings::relayStandby; needs Battery control on).
*/
#pragma once

namespace ctrelay
{
	void begin();		// Sets the pin from the saved setting
	void apply();		// After the setting changes
	bool on();
}
