#include "CtRelay.h"

#include <Arduino.h>

#include "pins.h"
#include "Control.h"
#include "Log.h"
#include "Settings.h"

namespace ctrelay
{
	void begin()
	{
		pinMode(PIN_CT_RELAY, OUTPUT);
		apply();
	}

	void apply()
	{
		const Settings& s = settings::get();
		digitalWrite(PIN_CT_RELAY, s.relayFitted && s.ctRelay ? HIGH : LOW);
		if (s.relayFitted) LOGF("Relay %s", s.ctRelay ? "high: house fed from the garage, CT cut" : "low: house on its own system");
		control::scheduleChanged();		// Relay on = battery standby (Settings::relayStandby)
	}

	bool on() { return settings::get().relayFitted && settings::get().ctRelay; }
}
