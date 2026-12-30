#include "Settings.h"

#include <Preferences.h>
#include <string.h>

#include "config.h"
#include "Log.h"

namespace
{
	Settings current;
	Preferences prefs;
	const char* NAMESPACE = "s2t";

	template <typename T>
	T clampValue(T value, T low, T high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	void validate(Settings& s)
	{
		if (timezones::find(s.timeZone) < 0)
		{
			strlcpy(s.timeZone, timezones::find(CLOCK_TIMEZONE) < 0 ? timezones::name(0) : CLOCK_TIMEZONE, sizeof(s.timeZone));
		}
		if (!settings::validDeviceName(s.deviceName))
		{
			strlcpy(s.deviceName, DEVICE_NAME, sizeof(s.deviceName));
		}
		if (!s.relayFitted) s.ctRelay = false;
		if (s.screenTimeoutSeconds != 0)
		{
			s.screenTimeoutSeconds = clampValue<uint16_t>(s.screenTimeoutSeconds, 10, 3600);
		}
		s.maxSoc = clampValue<uint8_t>(s.maxSoc, 20, 100);
		s.minSoc = clampValue<uint8_t>(s.minSoc, 0, 90);
		if (s.minSoc + 10 > s.maxSoc) s.minSoc = static_cast<uint8_t>(s.maxSoc - 10);	// Keep them apart
		if (s.floorAction > 1) s.floorAction = 0;
		if (s.model > 2) s.model = 0;
		for (uint8_t i = 0; i < PERIODS; i++)
		{
			settings::validatePeriod(s.charge[i]);
			settings::validatePeriod(s.discharge[i]);
		}
	}

	// Periods are stored as blobs: "chg0".."chg4", "dis0".."dis4".  A key that isn't there yet (a new
	// box, or a period never changed) is checked for first: reading a missing blob makes the
	// Preferences library log an error.
	void periodKey(char* out, size_t size, bool charge, uint8_t i)
	{
		snprintf(out, size, "%s%u", charge ? "chg" : "dis", i);
	}

	void loadPeriod(const char* key, Period& p)
	{
		Period stored;
		if (prefs.isKey(key) && prefs.getBytesLength(key) == sizeof(stored) && prefs.getBytes(key, &stored, sizeof(stored)) == sizeof(stored))
		{
			p = stored;
		}
	}

	void savePeriod(const char* key, const Period& p)
	{
		Period stored;
		if (prefs.isKey(key) && prefs.getBytesLength(key) == sizeof(stored) && prefs.getBytes(key, &stored, sizeof(stored)) == sizeof(stored) &&
			memcmp(&stored, &p, sizeof(stored)) == 0)
		{
			return;		// Unchanged: no flash write
		}
		prefs.putBytes(key, &p, sizeof(p));
	}

}

namespace settings
{
	void begin()
	{
		prefs.begin(NAMESPACE, false);
		const Settings defaults;
		current.screenTimeoutSeconds = prefs.getUShort("scrTo", defaults.screenTimeoutSeconds);
		if (prefs.isKey("tz")) prefs.getString("tz", current.timeZone, sizeof(current.timeZone));
		current.model = prefs.getUChar("model", defaults.model);
		current.relayFitted = prefs.getBool("relayFit", defaults.relayFitted);
		current.ctRelay = prefs.getBool("ctRelay", defaults.ctRelay);
		if (prefs.isKey("name")) prefs.getString("name", current.deviceName, sizeof(current.deviceName));
		if (prefs.isKey("ssid")) prefs.getString("ssid", current.wifiSsid, sizeof(current.wifiSsid));
		if (prefs.isKey("wpass")) prefs.getString("wpass", current.wifiPassword, sizeof(current.wifiPassword));
		current.modbusTcpWrites = prefs.getBool("mtcpWr", defaults.modbusTcpWrites);
		current.control = prefs.getBool("ctl", defaults.control);
		current.maxSoc = prefs.getUChar("maxSoc", defaults.maxSoc);
		current.minSoc = prefs.getUChar("minSoc", defaults.minSoc);
		current.floorAction = prefs.getUChar("floorAct", defaults.floorAction);
		current.relayStandby = prefs.getBool("relayStby", defaults.relayStandby);
		for (uint8_t i = 0; i < PERIODS; i++)
		{
			char key[8];
			periodKey(key, sizeof(key), true, i);
			loadPeriod(key, current.charge[i]);
			periodKey(key, sizeof(key), false, i);
			loadPeriod(key, current.discharge[i]);
		}
		validate(current);
		LOGF("Settings: inverter model %u, screen %us, time zone %s, relay %s", current.model, current.screenTimeoutSeconds, current.timeZone,
			 !current.relayFitted ? "not fitted" : current.ctRelay ? "high (CT cut)" : "low (CT on)");
		LOGF("Device name %s, WiFi %s", current.deviceName, current.wifiSsid[0] ? current.wifiSsid : "(built-in network)");
		LOGF("Modbus TCP writes %s", current.modbusTcpWrites ? "allowed (0x1200-0x1215)" : "off");
		LOGF("Battery control %s; limits %u-%u%%, at floor %s; relay on = %s", current.control ? "ON" : "off", current.minSoc,
			 current.maxSoc, current.floorAction ? "auto" : "standby", current.relayStandby ? "standby" : "relay only");
	}

	void validatePeriod(Period& p)
	{
		p.start = p.start % (24 * 60);
		p.end = p.end % (24 * 60);
		p.watts = clampValue<uint16_t>(p.watts, 0, maxWatts());
		p.soc = clampValue<uint8_t>(p.soc, 0, 100);
	}

	uint16_t maxWatts()
	{
		return current.model == 0 ? CONTROL_MAX_WATTS : CONTROL_MAX_WATTS_HYBRID;	// 0: ME3000SP
	}

	Settings& get()
	{
		return current;
	}

	bool validDeviceName(const char* name)
	{
		// A hostname: letters, digits and '-', not starting or ending with '-', 1-31 characters.
		const size_t n = strlen(name);
		if (n == 0 || n >= sizeof(Settings::deviceName) || name[0] == '-' || name[n - 1] == '-') return false;
		for (size_t i = 0; i < n; i++)
		{
			const char c = name[i];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
		}
		return true;
	}

	void save()
	{
		validate(current);
		// Preferences only writes to flash when a value actually changes.
		prefs.putUShort("scrTo", current.screenTimeoutSeconds);
		prefs.putString("tz", current.timeZone);
		prefs.putUChar("model", current.model);
		prefs.putBool("relayFit", current.relayFitted);
		prefs.putBool("ctRelay", current.ctRelay);
		prefs.putString("name", current.deviceName);
		prefs.putString("ssid", current.wifiSsid);
		prefs.putString("wpass", current.wifiPassword);
		prefs.putBool("mtcpWr", current.modbusTcpWrites);
		prefs.putBool("ctl", current.control);
		prefs.putUChar("maxSoc", current.maxSoc);
		prefs.putUChar("minSoc", current.minSoc);
		prefs.putUChar("floorAct", current.floorAction);
		prefs.putBool("relayStby", current.relayStandby);
		for (uint8_t i = 0; i < PERIODS; i++)
		{
			char key[8];
			periodKey(key, sizeof(key), true, i);
			savePeriod(key, current.charge[i]);
			periodKey(key, sizeof(key), false, i);
			savePeriod(key, current.discharge[i]);
		}
		LOGF("Settings saved");
	}
}
