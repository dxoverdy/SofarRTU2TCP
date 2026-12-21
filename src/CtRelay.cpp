#include "CtRelay.h"

#include <Arduino.h>

#include "pins.h"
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
		digitalWrite(PIN_CT_RELAY, settings::get().ctRelay ? HIGH : LOW);
		LOGF("CT relay %s", settings::get().ctRelay ? "on" : "off");
	}

	bool on() { return settings::get().ctRelay; }
}
