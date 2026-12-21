/*
CtRelay.h - the relay the old Sofar2mqtt switched for its CT ("set/relay/high|low" over MQTT).
Now a setting (panel, web API), kept in flash and applied at boot.
*/
#pragma once

namespace ctrelay
{
	void begin();		// Sets the pin from the saved setting
	void apply();		// After the setting changes
	bool on();
}
