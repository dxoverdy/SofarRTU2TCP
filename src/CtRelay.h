/*
CtRelay.h - the CT relay (the old Sofar2mqtt's "set/relay/high|low" over MQTT).  High (energised):
the inverter's CT is cut, e.g. while its load is switched over to another supply; low: the CT is
connected - normal.  Only with Settings::relayFitted (SofarRTU2TCP > CT relay > Fitted); otherwise the
pin is held low.
Now a setting, kept in flash and applied at boot: panel (Battery > CT relay), web API
(POST /api/settings ctRelay=1/0, or /api/relay), Modbus TCP register 0xA00A.  As in the old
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
